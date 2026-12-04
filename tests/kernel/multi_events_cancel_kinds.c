// What a cancel of a simple event or a message pipe does to the multiple waits on it. Every thread
// runs on core 0, the waiters at 0xB0 below the main thread at 0x60, so a waiter that a cancel woke
// can't run before the main thread blocks in a join. The main thread reads what it needs before it
// joins a waiter, and prints after the joins. The cases:
// - plain cancel: CancelEvent ends a wait on E (A) and F (A). E keeps its B bit and user data, and
//   the entry records E with the cancel result.
// - set pattern, C: CancelEventWithSetPattern ends the same wait, then E holds only C with the
//   cancel's user data.
// - set pattern, the waited bit, AND: a cancel with A set ends the E part of an AND wait. The wait
//   still goes on until F is set.
// - pipe cancel, node only: a cancel of an empty pipe leaves an OR wait on the pipe (0x1) and F (A)
//   waiting. A try send after it ends the wait.
// - pipe cancel, receiver and node: a blocked receive and an OR wait on the pipe. The cancel counts
//   the receiver, and the wait on the pipe stays until F is set.
// - pipe cancel, data exist bit: a cancel clears the data exist bit 0x10000 and keeps the 0x1 bit.
//   A later try send sets 0x10000 again and ends a wait on it.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
#define MULTI_EVENTS_WAIT_ID ((SceUID)0x80000000)

// Each wait gets three times the test's wait limit, so a wait that stays queued still ends
#define WAIT_LIMIT (3 * TEST_WAIT_US)

// The size of the test pipes
#define PIPE_BUF_SIZE 0x100

// The user data of the cancel that sets C
#define CANCEL_USER_DATA 0x55

// What the multiple wait thread M waits for, and what it gets back
typedef struct Job {
    WaitEvent events[2];
    SceUInt32 mode;
    ResultEvent results[2];
    int result;
    volatile int returned;
} Job;

static Job m_job;
static SceUID m_thread;

// The object a cancel is run on, which gets 1 in the is for labels
static SceUID target;
// The fresh event F of each case, which gets 2 in the is for labels
static SceUID f_event;

static SceUID r_thread;
static SceUID r_pipe;
static volatile int r_returned;
static int r_result;
static SceSize r_moved;
static char r_buf[4];

static const char message[4] = { 1, 2, 3, 4 };

// Waits on the events of M, with the wait limit as its timeout
static int m_waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = WAIT_LIMIT;
    m_job.result = sceKernelWaitMultipleEvents(m_job.events, 2, m_job.mode, m_job.results, &timeout);
    m_job.returned = 1;
    return 0;
}

// Sets the mode of M, and clears its results
static void set_m_job(SceUInt32 mode) {
    m_job.mode = mode;
    m_job.result = 0xDEAD;
    m_job.returned = 0;
    sceClibMemset(m_job.results, 0xAA, sizeof(m_job.results));
}

// Starts M on core 0, and returns once it is in its wait or has returned
static void start_m(void) {
    m_thread = sceKernelCreateThread("waiter", m_waiter, WAITER_PRIORITY, 0x4000, 0,
                                     SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(m_thread, 0, NULL);
    TEST_WAIT_FOR(test_in_wait(m_thread, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID) || m_job.returned);
}

// Returns whether M is still in its multiple wait
static int m_still_waits(void) {
    return test_in_wait(m_thread, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID);
}

// Waits for M to end, then deletes it
static void join_m(void) {
    test_join_thread(m_thread);
}

// Receives 4 bytes from r_pipe on R, with the wait limit as its timeout
static int r_receiver(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = WAIT_LIMIT;
    r_result = sceKernelReceiveMsgPipe(r_pipe, r_buf, sizeof(r_buf), MSG_PIPE_MODE_FULL, &r_moved, &timeout);
    r_returned = 1;
    return 0;
}

// Starts R on core 0 with a receive on pipe, and returns once it is in its receive or has returned
static void start_r(SceUID pipe) {
    r_pipe = pipe;
    r_returned = 0;
    r_result = 0xDEAD;
    sceClibMemset(r_buf, 0xAA, sizeof(r_buf));
    r_thread = sceKernelCreateThread("receiver", r_receiver, WAITER_PRIORITY, 0x4000, 0,
                                     SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(r_thread, 0, NULL);
    TEST_WAIT_FOR(test_in_wait(r_thread, WAIT_TYPE_MSG_PIPE, pipe) || r_returned);
}

// Returns the pattern of the event or pipe, or 0xDEAD if it can't be read
static SceUInt32 pattern_of(SceUID object) {
    SceUInt32 pattern = 0xDEAD;
    if (sceKernelGetEventPattern(object, &pattern) < 0)
        return 0xDEAD;
    return pattern;
}

// Returns the number of threads waiting on the event, as its info reports them
static SceUInt32 waiters_of(SceUID event) {
    EventInfo info = { .size = sizeof(info), .numWaitThreads = 0xDEAD };
    sceKernelGetEventInfo(event, &info);
    return info.numWaitThreads;
}

// Returns 1 for the cancelled object, 2 for F, and 0 for anything else
static int is_for(SceUID id) {
    if (id == target)
        return 1;
    if (id == f_event)
        return 2;
    return 0;
}

// Creates a manual reset simple event with no bits
static SceUID create_manual_event(const char *name) {
    return sceKernelCreateSimpleEvent(name, EVENT_ATTR_MANUAL_RESET, 0, NULL);
}

// Creates an empty message pipe of the test size
static SceUID create_pipe(void) {
    return sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, PIPE_BUF_SIZE, NULL);
}

// A plain cancel of E ends the OR wait on E (A) and F (A), and E keeps its B bit
static void plain_cancel(void) {
    const SceUID e = create_manual_event("e");
    f_event = create_manual_event("f");
    target = e;
    sceKernelSetEvent(e, EVENT_BIT_B, 0x11);
    set_m_job(EVENT_WAIT_MODE_OR);
    m_job.events[0] = (WaitEvent){ e, EVENT_BIT_A };
    m_job.events[1] = (WaitEvent){ f_event, EVENT_BIT_A };
    start_m();
    SceUInt32 count;
    sceClibMemset(&count, 0xAA, sizeof(count));
    const int cancel = sceKernelCancelEvent(e, &count);
    const SceUInt32 pattern_after = pattern_of(e);
    SceUInt32 poll_bits;
    SceUInt64 poll_data;
    sceClibMemset(&poll_bits, 0xAA, sizeof(poll_bits));
    sceClibMemset(&poll_data, 0xAA, sizeof(poll_data));
    const int poll = sceKernelPollEvent(e, EVENT_BIT_B, &poll_bits, &poll_data);
    join_m();
    PRINT("set pattern, plain cancel: the cancel", cancel);
    PRINT("set pattern, plain cancel: the count", count);
    PRINT("set pattern, plain cancel: M's call", m_job.result);
    PRINT("set pattern, plain cancel: entry 0 is for", is_for(m_job.results[0].eventId));
    PRINT("set pattern, plain cancel: entry 0 result", m_job.results[0].result);
    PRINT("set pattern, plain cancel: entry 0 bits", m_job.results[0].resultPattern);
    PRINT("set pattern, plain cancel: entry 0 user data", (int)m_job.results[0].userData);
    PRINT("set pattern, plain cancel: E's pattern after", pattern_after);
    PRINT("set pattern, plain cancel: the poll of B", poll);
    PRINT("set pattern, plain cancel: the poll's user data", (int)poll_data);
    sceKernelDeleteSimpleEvent(e);
    sceKernelDeleteSimpleEvent(f_event);
}

// A cancel of E with C set ends the same wait, and E gets C with the user data
static void set_pattern_c(void) {
    const SceUID e = create_manual_event("e");
    f_event = create_manual_event("f");
    target = e;
    sceKernelSetEvent(e, EVENT_BIT_B, 0x11);
    set_m_job(EVENT_WAIT_MODE_OR);
    m_job.events[0] = (WaitEvent){ e, EVENT_BIT_A };
    m_job.events[1] = (WaitEvent){ f_event, EVENT_BIT_A };
    start_m();
    SceUInt32 count;
    sceClibMemset(&count, 0xAA, sizeof(count));
    const int cancel = sceKernelCancelEventWithSetPattern(e, EVENT_BIT_C, CANCEL_USER_DATA, &count);
    const SceUInt32 pattern_after = pattern_of(e);
    SceUInt32 poll_bits;
    SceUInt64 poll_data;
    sceClibMemset(&poll_bits, 0xAA, sizeof(poll_bits));
    sceClibMemset(&poll_data, 0xAA, sizeof(poll_data));
    const int poll = sceKernelPollEvent(e, EVENT_BIT_C, &poll_bits, &poll_data);
    join_m();
    PRINT("set pattern, C: the cancel", cancel);
    PRINT("set pattern, C: the count", count);
    PRINT("set pattern, C: M's call", m_job.result);
    PRINT("set pattern, C: entry 0 is for", is_for(m_job.results[0].eventId));
    PRINT("set pattern, C: entry 0 result", m_job.results[0].result);
    PRINT("set pattern, C: entry 0 bits", m_job.results[0].resultPattern);
    PRINT("set pattern, C: entry 0 user data", (int)m_job.results[0].userData);
    PRINT("set pattern, C: E's pattern after", pattern_after);
    PRINT("set pattern, C: the poll of C", poll);
    PRINT("set pattern, C: the poll's user data", (int)poll_data);
    sceKernelDeleteSimpleEvent(e);
    sceKernelDeleteSimpleEvent(f_event);
}

// A cancel with A set on E leaves the AND wait on F (A) waiting, until F is set
static void set_pattern_and(void) {
    const SceUID e = create_manual_event("e");
    f_event = create_manual_event("f");
    target = e;
    set_m_job(EVENT_WAIT_MODE_AND);
    m_job.events[0] = (WaitEvent){ e, EVENT_BIT_A };
    m_job.events[1] = (WaitEvent){ f_event, EVENT_BIT_A };
    start_m();
    SceUInt32 count;
    sceClibMemset(&count, 0xAA, sizeof(count));
    const int cancel = sceKernelCancelEventWithSetPattern(e, EVENT_BIT_A, 0x33, &count);
    const int still_after_cancel = m_still_waits();
    const SceUInt32 pattern_after = pattern_of(e);
    const SceUInt32 waiters_after = waiters_of(e);
    const int set_f = sceKernelSetEvent(f_event, EVENT_BIT_A, 0x22);
    join_m();
    PRINT("set pattern, the waited bit, AND: the cancel", cancel);
    PRINT("set pattern, the waited bit, AND: the count", count);
    PRINT("set pattern, the waited bit, AND: M still waits after the cancel", still_after_cancel);
    PRINT("set pattern, the waited bit, AND: E's pattern after", pattern_after);
    PRINT("set pattern, the waited bit, AND: E's waiting threads after", waiters_after);
    PRINT("set pattern, the waited bit, AND: the set of F", set_f);
    PRINT("set pattern, the waited bit, AND: M's call", m_job.result);
    PRINT("set pattern, the waited bit, AND: entry 0 is for", is_for(m_job.results[0].eventId));
    PRINT("set pattern, the waited bit, AND: entry 0 result", m_job.results[0].result);
    PRINT("set pattern, the waited bit, AND: entry 0 bits", m_job.results[0].resultPattern);
    PRINT("set pattern, the waited bit, AND: entry 0 user data", (int)m_job.results[0].userData);
    PRINT("set pattern, the waited bit, AND: entry 1 is for", is_for(m_job.results[1].eventId));
    PRINT("set pattern, the waited bit, AND: entry 1 result", m_job.results[1].result);
    PRINT("set pattern, the waited bit, AND: entry 1 bits", m_job.results[1].resultPattern);
    PRINT("set pattern, the waited bit, AND: entry 1 user data", (int)m_job.results[1].userData);
    sceKernelDeleteSimpleEvent(e);
    sceKernelDeleteSimpleEvent(f_event);
}

// A cancel of an empty pipe leaves the wait on its node, and a try send ends that wait
static void pipe_node_only(void) {
    const SceUID pipe = create_pipe();
    f_event = create_manual_event("f");
    target = pipe;
    set_m_job(EVENT_WAIT_MODE_OR);
    m_job.events[0] = (WaitEvent){ pipe, EVENT_IN };
    m_job.events[1] = (WaitEvent){ f_event, EVENT_BIT_A };
    start_m();
    int senders = 0xAA;
    int receivers = 0xAA;
    const int cancel = sceKernelCancelMsgPipe(pipe, &senders, &receivers);
    const int still_after_cancel = m_still_waits();
    const int send = sceKernelTrySendMsgPipe(pipe, (void *)message, sizeof(message), MSG_PIPE_MODE_FULL, NULL);
    join_m();
    PRINT("pipe cancel, node only: the cancel", cancel);
    PRINT("pipe cancel, node only: senders counted", senders);
    PRINT("pipe cancel, node only: receivers counted", receivers);
    PRINT("pipe cancel, node only: M still waits after the cancel", still_after_cancel);
    PRINT("pipe cancel, node only: the try send", send);
    PRINT("pipe cancel, node only: M's call", m_job.result);
    PRINT("pipe cancel, node only: entry 0 is for", is_for(m_job.results[0].eventId));
    PRINT("pipe cancel, node only: entry 0 result", m_job.results[0].result);
    PRINT("pipe cancel, node only: entry 0 bits", m_job.results[0].resultPattern);
    PRINT("pipe cancel, node only: entry 0 user data high half", (int)(m_job.results[0].userData >> 32));
    sceKernelDeleteMsgPipe(pipe);
    sceKernelDeleteSimpleEvent(f_event);
}

// A cancel of a pipe with a blocked receive counts the receiver, and the wait on the pipe stays
static void pipe_receiver_and_node(void) {
    const SceUID pipe = create_pipe();
    f_event = create_manual_event("f");
    target = pipe;
    start_r(pipe);
    set_m_job(EVENT_WAIT_MODE_OR);
    m_job.events[0] = (WaitEvent){ pipe, EVENT_IN };
    m_job.events[1] = (WaitEvent){ f_event, EVENT_BIT_A };
    start_m();
    int senders = 0xAA;
    int receivers = 0xAA;
    const int cancel = sceKernelCancelMsgPipe(pipe, &senders, &receivers);
    const int still_after_cancel = m_still_waits();
    sceKernelSetEvent(f_event, EVENT_BIT_A, 0x22);
    join_m();
    test_join_thread(r_thread);
    PRINT("pipe cancel, receiver and node: the cancel", cancel);
    PRINT("pipe cancel, receiver and node: senders counted", senders);
    PRINT("pipe cancel, receiver and node: receivers counted", receivers);
    PRINT("pipe cancel, receiver and node: R's result", r_result);
    PRINT("pipe cancel, receiver and node: M still waits after the cancel", still_after_cancel);
    PRINT("pipe cancel, receiver and node: M's call", m_job.result);
    PRINT("pipe cancel, receiver and node: entry 0 is for", is_for(m_job.results[0].eventId));
    PRINT("pipe cancel, receiver and node: entry 0 bits", m_job.results[0].resultPattern);
    PRINT("pipe cancel, receiver and node: entry 0 user data", (int)m_job.results[0].userData);
    sceKernelDeleteMsgPipe(pipe);
    sceKernelDeleteSimpleEvent(f_event);
}

// A cancel clears the data exist bit and keeps the sent bit, and a try send sets the data bit again
static void pipe_data_bit(void) {
    const SceUID pipe = create_pipe();
    f_event = create_manual_event("f");
    target = pipe;
    sceKernelTrySendMsgPipe(pipe, (void *)message, sizeof(message), MSG_PIPE_MODE_FULL, NULL);
    int senders = 0xAA;
    int receivers = 0xAA;
    const int cancel = sceKernelCancelMsgPipe(pipe, &senders, &receivers);
    const SceUInt32 pattern_after = pattern_of(pipe);
    const int data_bit = (pattern_after & 0x10000) != 0;
    const int sent_bit = (pattern_after & EVENT_IN) != 0;
    set_m_job(EVENT_WAIT_MODE_OR);
    m_job.events[0] = (WaitEvent){ pipe, 0x10000 };
    m_job.events[1] = (WaitEvent){ f_event, EVENT_BIT_A };
    start_m();
    const int waits = m_still_waits();
    const int second_send = sceKernelTrySendMsgPipe(pipe, (void *)message, sizeof(message), MSG_PIPE_MODE_FULL, NULL);
    join_m();
    PRINT("pipe cancel, data exist bit: the cancel", cancel);
    PRINT("pipe cancel, data exist bit: the data exist bit after the cancel", data_bit);
    PRINT("pipe cancel, data exist bit: the sent bit after the cancel", sent_bit);
    PRINT("pipe cancel, data exist bit: M waits", waits);
    PRINT("pipe cancel, data exist bit: the second try send", second_send);
    PRINT("pipe cancel, data exist bit: M's call", m_job.result);
    PRINT("pipe cancel, data exist bit: entry 0 is for", is_for(m_job.results[0].eventId));
    PRINT("pipe cancel, data exist bit: entry 0 bits", m_job.results[0].resultPattern);
    PRINT("pipe cancel, data exist bit: entry 0 user data high half", (int)(m_job.results[0].userData >> 32));
    sceKernelDeleteMsgPipe(pipe);
    sceKernelDeleteSimpleEvent(f_event);
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);

    plain_cancel();
    set_pattern_c();
    set_pattern_and();
    pipe_node_only();
    pipe_receiver_and_node();
    pipe_data_bit();

    test_exit();
    return 0;
}
