// What sceKernelCancelEvent and sceKernelCancelEventWithSetPattern do to the threads waiting on a
// message pipe. A message pipe is an event, so both calls take its UID. Every thread runs on core 0,
// the waiters at 0xB0 below the main thread at 0x60, so a waiter that a cancel woke can't run
// before the main thread blocks in a join. The main thread reads what it needs right after the
// cancel and prints after the joins. The cases:
// - receiver: R blocks in a receive of the empty pipe, P waits with sceKernelWaitEvent for A on the
//   pipe, a bit nothing sets, and M waits with OR on the pipe (0x1) and F (A). Then the pipe gets a
//   plain event cancel. A sceKernelCancelMsgPipe after it ends whatever still waits on the transfer,
//   and a set of F ends M if it still waits.
// - sender: the pipe gets up to 1024 try sends of 4 bytes, S blocks in a send, and P waits for A on
//   the pipe. Then the pipe gets an event cancel with the set pattern 0 and user data 0x33, and a
//   sceKernelCancelMsgPipe after it.
// On a PS Vita TV on firmware 3.65 an event cancel of a pipe ends only the event waits on it, P and
// M, and counts only them. R and S keep waiting on the transfer, still count in the pipe's event
// info, and end with the pipe cancel, which counts them.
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

static SceUID pipe;
static SceUID f_event;

static const char message[4] = { 1, 2, 3, 4 };

// What a transfer thread, R or S, gets back
static volatile int x_returned;
static int x_result;
static char x_buf[4];
static SceSize x_moved;

// What the plain event waiter P gets back
static volatile int p_returned;
static int p_result;

// What the multiple waiter M waits for and gets back
static WaitEvent m_events[2];
static ResultEvent m_results[2];
static volatile int m_returned;
static int m_result;

static int receiver(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = WAIT_LIMIT;
    x_result = sceKernelReceiveMsgPipe(pipe, x_buf, sizeof(x_buf), MSG_PIPE_MODE_FULL, &x_moved, &timeout);
    x_returned = 1;
    return 0;
}

static int sender(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = WAIT_LIMIT;
    x_result = sceKernelSendMsgPipe(pipe, (void *)message, sizeof(message), MSG_PIPE_MODE_FULL, &x_moved, &timeout);
    x_returned = 1;
    return 0;
}

// Waits for A on the pipe with sceKernelWaitEvent
static int plain_waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = WAIT_LIMIT;
    SceUInt32 bits = 0;
    SceUInt64 user_data = 0;
    p_result = sceKernelWaitEvent(pipe, EVENT_BIT_A, &bits, &user_data, &timeout);
    p_returned = 1;
    return 0;
}

static int multi_waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = WAIT_LIMIT;
    m_result = sceKernelWaitMultipleEvents(m_events, 2, EVENT_WAIT_MODE_OR, m_results, &timeout);
    m_returned = 1;
    return 0;
}

// Starts entry on core 0 below the main thread
static SceUID start_waiter(const char *name, SceKernelThreadEntry entry) {
    const SceUID thread = sceKernelCreateThread(name, entry, WAITER_PRIORITY, 0x4000, 0,
                                                SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(thread, 0, NULL);
    return thread;
}

// Starts the transfer thread with entry, and returns once it waits on the pipe or has returned
static SceUID start_transfer(const char *name, SceKernelThreadEntry entry) {
    x_returned = 0;
    x_result = 0xDEAD;
    const SceUID thread = start_waiter(name, entry);
    TEST_WAIT_FOR(test_in_wait(thread, WAIT_TYPE_MSG_PIPE, pipe) || x_returned);
    return thread;
}

// Starts P, and returns once it waits on the pipe or has returned
static SceUID start_plain(void) {
    p_returned = 0;
    p_result = 0xDEAD;
    const SceUID thread = start_waiter("plain", plain_waiter);
    TEST_WAIT_FOR(test_in_wait(thread, WAIT_TYPE_EVENT, pipe) || p_returned);
    return thread;
}

// Starts M, and returns once it is in its multiple wait or has returned
static SceUID start_multi(void) {
    m_returned = 0;
    m_result = 0xDEAD;
    sceClibMemset(m_results, 0xAA, sizeof(m_results));
    m_events[0] = (WaitEvent){ pipe, EVENT_IN };
    m_events[1] = (WaitEvent){ f_event, EVENT_BIT_A };
    const SceUID thread = start_waiter("multi", multi_waiter);
    TEST_WAIT_FOR(test_in_wait(thread, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID) || m_returned);
    return thread;
}

// Returns the number of threads waiting on the pipe, as its event info reports them
static SceUInt32 event_waiters(void) {
    EventInfo info = { .size = sizeof(info), .numWaitThreads = 0xDEAD };
    sceKernelGetEventInfo(pipe, &info);
    return info.numWaitThreads;
}

// Returns the pattern of the pipe, or 0xDEAD if it can't be read
static SceUInt32 pattern_of_pipe(void) {
    SceUInt32 pattern = 0xDEAD;
    if (sceKernelGetEventPattern(pipe, &pattern) < 0)
        return 0xDEAD;
    return pattern;
}

static void create_pipe(void) {
    pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, PIPE_BUF_SIZE, NULL);
}

// A plain event cancel of an empty pipe with a blocked receiver, an event waiter and a multiple waiter
static void receiver_case(void) {
    create_pipe();
    f_event = sceKernelCreateSimpleEvent("f", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    const SceUID r = start_transfer("receiver", receiver);
    const SceUID p = start_plain();
    const SceUID m = start_multi();
    const SceUInt32 before = event_waiters();
    SceUInt32 count = 0xDEAD;
    const int cancel = sceKernelCancelEvent(pipe, &count);
    const int r_waits = test_in_wait(r, WAIT_TYPE_MSG_PIPE, pipe);
    const int p_waits = test_in_wait(p, WAIT_TYPE_EVENT, pipe);
    const int m_waits = test_in_wait(m, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID);
    const SceUInt32 after = event_waiters();
    int senders = 0xAA;
    int receivers = 0xAA;
    const int pipe_cancel = sceKernelCancelMsgPipe(pipe, &senders, &receivers);
    sceKernelSetEvent(f_event, EVENT_BIT_A, 0x22);
    test_join_thread(r);
    test_join_thread(m);
    // P still waiting ends with the delete
    sceKernelDeleteMsgPipe(pipe);
    test_join_thread(p);
    sceKernelDeleteSimpleEvent(f_event);
    PRINT("receiver: event waiters before the cancel", before);
    PRINT("receiver: the event cancel", cancel);
    PRINT("receiver: the count", count);
    PRINT("receiver: R still receives after the cancel", r_waits);
    PRINT("receiver: P still waits after the cancel", p_waits);
    PRINT("receiver: M still waits after the cancel", m_waits);
    PRINT("receiver: event waiters after the cancel", after);
    PRINT("receiver: the pipe cancel", pipe_cancel);
    PRINT("receiver: receivers the pipe cancel counted", receivers);
    PRINT("receiver: R's receive", x_result);
    PRINT("receiver: P's wait", p_result);
    PRINT("receiver: M's call", m_result);
    PRINT("receiver: M's entry 0 is for the pipe", m_results[0].eventId == pipe);
    PRINT("receiver: M's entry 0 result", m_results[0].result);
}

// Try sends the message until the pipe refuses one, for at most 1024 sends, and returns whether one
// was refused
static int fill_pipe(void) {
    for (int i = 0; i < 1024; i++) {
        if (sceKernelTrySendMsgPipe(pipe, (void *)message, sizeof(message), MSG_PIPE_MODE_FULL, NULL) < 0)
            return 1;
    }
    return 0;
}

// An event cancel with a set pattern of a full pipe with a blocked sender and an event waiter
static void sender_case(void) {
    create_pipe();
    const int filled = fill_pipe();
    const SceUID s = start_transfer("sender", sender);
    const int s_blocked = test_in_wait(s, WAIT_TYPE_MSG_PIPE, pipe);
    const SceUID p = start_plain();
    const SceUInt32 before = event_waiters();
    SceUInt32 count = 0xDEAD;
    const int cancel = sceKernelCancelEventWithSetPattern(pipe, 0, 0x33, &count);
    const int s_waits = test_in_wait(s, WAIT_TYPE_MSG_PIPE, pipe);
    const int p_waits = test_in_wait(p, WAIT_TYPE_EVENT, pipe);
    const SceUInt32 after = event_waiters();
    const SceUInt32 pattern = pattern_of_pipe();
    int senders = 0xAA;
    int receivers = 0xAA;
    const int pipe_cancel = sceKernelCancelMsgPipe(pipe, &senders, &receivers);
    test_join_thread(s);
    sceKernelDeleteMsgPipe(pipe);
    test_join_thread(p);
    PRINT("sender: a try send was refused", filled);
    PRINT("sender: S blocked before the cancel", s_blocked);
    PRINT("sender: event waiters before the cancel", before);
    PRINT("sender: the event cancel", cancel);
    PRINT("sender: the count", count);
    PRINT("sender: S still sends after the cancel", s_waits);
    PRINT("sender: P still waits after the cancel", p_waits);
    PRINT("sender: event waiters after the cancel", after);
    PRINT("sender: the pattern after the cancel", pattern);
    PRINT("sender: the pipe cancel", pipe_cancel);
    PRINT("sender: senders the pipe cancel counted", senders);
    PRINT("sender: S's send", x_result);
    PRINT("sender: P's wait", p_result);
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);

    receiver_case();
    sender_case();

    test_exit();
    return 0;
}
