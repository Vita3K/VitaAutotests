// What a multiple wait does to the senders and receivers of a message pipe when its node leaves the
// pipe. A node leaves when the thread of the multiple wait M runs again after its wait ended
// through another event. The pipe checks its waiting senders at that point, and the test looks for
// a sender that moves its bytes because of it. Every thread runs on core 0, the waiters at 0xB0
// below the main thread at 0x60, so a woken waiter can't run before the main thread blocks in a
// join. M waits for bit 0x100 of the pipe, which nothing posts, and for bit A of a simple event F,
// which the main thread sets. The main thread reads each state before it joins a waiter, and
// prints after the joins. Every pipe holds 0x1000 bytes and every send or receive is a FULL one.
// Cases:
// - senders first: the pipe holds 0xC00 bytes, a sender of 0x800 bytes and a sender of 0x100 bytes
//   wait for room, then M waits. F ends M's wait, and M leaves the pipe when it runs. The test
//   reads whether either sender moved bytes. Then a try receive of 0xC00 frees the room for both,
//   and a last try receive reads what is left.
// - head times out: the same senders and M, but the first sender has a timeout of half a second.
//   The timeout ends its wait, and the test reads whether the second sender moves its bytes with
//   M's node still in the pipe's queue. Then F ends M and the senders' bytes are read.
// - receiver: a receive of 8 bytes waits, then M waits. F ends M's wait. The test reads whether
//   the receiver is still waiting, then a try send of 8 bytes gives it its bytes.
// - M first: M waits on the empty pipe, then a try send fills 0xC00 bytes, which doesn't end M's
//   wait, then the two senders wait behind M's node. The rest is as in the first case.
//
// On a PS Vita TV on firmware 3.65 M's node leaving the pipe moves no bytes for the blocked
// senders, which go on only with a receive. The pipe's info counts M with the waiting senders and
// with the waiting receivers. A head sender that times out lets the next sender move its bytes.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
#define MULTI_EVENTS_WAIT_ID ((SceUID)0x80000000)
#define WAIT_LIMIT (3 * TEST_WAIT_US)
#define HEAD_TIMEOUT_US 500000
#define NOT_DONE 0xDEAD

#define CAPACITY 0x1000
#define FILL_SIZE 0xC00
#define FIRST_SIZE 0x800
#define SECOND_SIZE 0x100
// The bit of a pipe that only opening it posts, so nothing ends the wait for it
#define PIPE_NEVER 0x100

#define FILL_BYTE 0x11
#define FIRST_BYTE 0x22
#define SECOND_BYTE 0x33

typedef struct Sender {
    char data[FIRST_SIZE];
    SceSize size;
    SceUInt32 timeout;
    SceSize moved;
    int result;
    volatile int returned;
    SceUID thread;
} Sender;

static Sender senders[2];

static SceUID pipe;
static SceUID f_event;

static WaitEvent m_events[2];
static ResultEvent m_results[2];
static int m_result;
static volatile int m_returned;
static SceUID m_thread;

static SceUID r_thread;
static SceSize r_moved;
static int r_result;
static volatile int r_returned;
static char r_buf[8];

static char fill_buf[FILL_SIZE];
static char drain_buf[CAPACITY];

// Sends the bytes of the sender at index arg in FULL mode and keeps what the call returned
static int sender_entry(SceSize args, void *argp) {
    (void)args;
    Sender *const sender = &senders[*(const int *)argp];
    SceUInt32 timeout = sender->timeout;
    sender->result = sceKernelSendMsgPipe(pipe, sender->data, sender->size, MSG_PIPE_MODE_FULL, &sender->moved, &timeout);
    sender->returned = 1;
    return 0;
}

// Sets the sender's bytes and timeout and clears what it returns
static void init_sender(int index, char byte, SceSize size, SceUInt32 timeout) {
    Sender *const sender = &senders[index];
    sceClibMemset(sender->data, byte, size);
    sender->size = size;
    sender->timeout = timeout;
    sender->moved = NOT_DONE;
    sender->result = NOT_DONE;
    sender->returned = 0;
}

// Starts the sender and returns once it waits on the pipe or has returned
static void start_sender(int index) {
    Sender *const sender = &senders[index];
    sender->thread = sceKernelCreateThread("sender", sender_entry, WAITER_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(sender->thread, sizeof(index), &index);
    TEST_WAIT_FOR(test_in_wait(sender->thread, WAIT_TYPE_MSG_PIPE, pipe) || sender->returned);
}

// Returns whether the sender waits on the pipe
static int sender_waits(int index) {
    return test_in_wait(senders[index].thread, WAIT_TYPE_MSG_PIPE, pipe);
}

// Waits for the sender to return, then deletes its thread
static void join_sender(int index) {
    test_join_thread(senders[index].thread);
}

// Waits for the events of M with the wait limit as its timeout
static int m_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = WAIT_LIMIT;
    m_result = sceKernelWaitMultipleEvents(m_events, 2, EVENT_WAIT_MODE_OR, m_results, &timeout);
    m_returned = 1;
    return 0;
}

// Starts M with a wait on the pipe's never bit and on bit A of F, and returns once it waits
static void start_m(void) {
    m_events[0] = (WaitEvent){ pipe, PIPE_NEVER };
    m_events[1] = (WaitEvent){ f_event, EVENT_BIT_A };
    sceClibMemset(m_results, 0xAA, sizeof(m_results));
    m_result = NOT_DONE;
    m_returned = 0;
    m_thread = sceKernelCreateThread("waiter", m_entry, WAITER_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(m_thread, 0, NULL);
    TEST_WAIT_FOR(test_in_wait(m_thread, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID) || m_returned);
}

// Returns whether M is in its multiple wait
static int m_waits(void) {
    return test_in_wait(m_thread, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID);
}

// Receives 8 bytes in FULL mode and keeps what the call returned
static int r_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = WAIT_LIMIT;
    r_result = sceKernelReceiveMsgPipe(pipe, r_buf, sizeof(r_buf), MSG_PIPE_MODE_FULL, &r_moved, &timeout);
    r_returned = 1;
    return 0;
}

// Starts the receiver and returns once it waits on the pipe or has returned
static void start_r(void) {
    r_moved = NOT_DONE;
    r_result = NOT_DONE;
    r_returned = 0;
    r_thread = sceKernelCreateThread("receiver", r_entry, WAITER_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(r_thread, 0, NULL);
    TEST_WAIT_FOR(test_in_wait(r_thread, WAIT_TYPE_MSG_PIPE, pipe) || r_returned);
}

// Creates a pipe of the test size and the event F
static void create_objects(void) {
    pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, CAPACITY, NULL);
    f_event = sceKernelCreateSimpleEvent("f", EVENT_ATTR_MANUAL_RESET, 0, NULL);
}

// Deletes the pipe and the event F
static void delete_objects(void) {
    sceKernelDeleteMsgPipe(pipe);
    sceKernelDeleteSimpleEvent(f_event);
}

// Returns the free size of the pipe, or NOT_DONE if its info can't be read
static SceUInt32 free_size(void) {
    SceKernelMppInfo info = { .size = sizeof(info) };
    if (sceKernelGetMsgPipeInfo(pipe, &info) < 0)
        return NOT_DONE;
    return info.freeSize;
}

// Returns the number of waiting senders the pipe's info reports
static SceUInt32 send_waiters(void) {
    SceKernelMppInfo info = { .size = sizeof(info), .numSendWaitThreads = NOT_DONE };
    sceKernelGetMsgPipeInfo(pipe, &info);
    return info.numSendWaitThreads;
}

// Returns the number of waiting receivers the pipe's info reports
static SceUInt32 receive_waiters(void) {
    SceKernelMppInfo info = { .size = sizeof(info), .numReceiveWaitThreads = NOT_DONE };
    sceKernelGetMsgPipeInfo(pipe, &info);
    return info.numReceiveWaitThreads;
}

// Fills the pipe with FILL_SIZE bytes of the fill byte and returns the send's result
static int fill_pipe(void) {
    sceClibMemset(fill_buf, FILL_BYTE, sizeof(fill_buf));
    return sceKernelTrySendMsgPipe(pipe, fill_buf, sizeof(fill_buf), MSG_PIPE_MODE_FULL, NULL);
}

// Returns whether size bytes of buf from offset all equal byte
static int bytes_are(const char *buf, SceSize offset, SceSize size, char byte) {
    for (SceSize i = 0; i < size; i++) {
        if (buf[offset + i] != byte)
            return 0;
    }
    return 1;
}

// Sets F, which ends M's wait, and returns the set's result
static int end_m_by_f(void) {
    return sceKernelSetEvent(f_event, EVENT_BIT_A, 0x22);
}

// Waits for M to end, then deletes it
static void join_m(void) {
    test_join_thread(m_thread);
}

// Prints what M's call returned
static void print_m(const char *label) {
    PRINTF(m_result, "%s: M's call", label);
    PRINTF(m_results[0].eventId == f_event ? 2 : m_results[0].eventId == pipe ? 1 : 0, "%s: M entry 0 is for", label);
    PRINTF(m_results[0].resultPattern, "%s: M entry 0 bits", label);
}

// What a case reads about the senders before it joins anyone
typedef struct SenderState {
    int first_waits;
    int second_waits;
    SceSize first_moved;
    SceSize second_moved;
    SceUInt32 free;
    SceUInt32 waiters;
} SenderState;

// Reads whether the senders wait, what they moved, and the pipe's free size and send waiters
static SenderState read_senders(void) {
    return (SenderState){
        .first_waits = sender_waits(0),
        .second_waits = sender_waits(1),
        .first_moved = senders[0].moved,
        .second_moved = senders[1].moved,
        .free = free_size(),
        .waiters = send_waiters(),
    };
}

// Prints a SenderState under the label and the moment it was read
static void print_senders(const char *label, const char *when, SenderState state) {
    PRINTF(state.first_waits, "%s: sender 0 waits %s", label, when);
    PRINTF(state.second_waits, "%s: sender 1 waits %s", label, when);
    PRINTF(state.first_moved, "%s: sender 0 moved %s", label, when);
    PRINTF(state.second_moved, "%s: sender 1 moved %s", label, when);
    PRINTF(state.free, "%s: free size %s", label, when);
    PRINTF(state.waiters, "%s: send waiters %s", label, when);
}

// With both senders still waiting, receives everything in the ring with one try receive. The
// receive gives room for both senders. Then it joins them, reads what is left in the pipe, and
// prints.
static void drain_and_print(const char *label) {
    SceSize size = NOT_DONE;
    sceClibMemset(drain_buf, 0xAA, sizeof(drain_buf));
    const int receive = sceKernelTryReceiveMsgPipe(pipe, drain_buf, FILL_SIZE, MSG_PIPE_MODE_FULL, &size);
    const SenderState after = read_senders();
    const int fill_ok = bytes_are(drain_buf, 0, FILL_SIZE, FILL_BYTE);
    join_sender(0);
    join_sender(1);
    SceSize rest_size = NOT_DONE;
    const int rest = sceKernelTryReceiveMsgPipe(pipe, drain_buf, FIRST_SIZE + SECOND_SIZE, MSG_PIPE_MODE_FULL, &rest_size);
    const int first_ok = bytes_are(drain_buf, 0, FIRST_SIZE, FIRST_BYTE);
    const int second_ok = bytes_are(drain_buf, FIRST_SIZE, SECOND_SIZE, SECOND_BYTE);
    PRINTF(receive, "%s: the try receive", label);
    PRINTF(size, "%s: the received size", label);
    PRINTF(fill_ok, "%s: the received bytes are the fill", label);
    print_senders(label, "after the receive", after);
    PRINTF(senders[0].result, "%s: sender 0 result", label);
    PRINTF(senders[1].result, "%s: sender 1 result", label);
    PRINTF(rest, "%s: the second try receive", label);
    PRINTF(rest_size, "%s: the second received size", label);
    PRINTF(first_ok, "%s: the second receive starts with sender 0's bytes", label);
    PRINTF(second_ok, "%s: the second receive ends with sender 1's bytes", label);
}

// The senders wait first, then M. F ends M, and the test reads the senders after M's node left
static void senders_first(void) {
    const char *const label = "senders first";
    create_objects();
    const int fill = fill_pipe();
    init_sender(0, FIRST_BYTE, FIRST_SIZE, WAIT_LIMIT);
    init_sender(1, SECOND_BYTE, SECOND_SIZE, WAIT_LIMIT);
    start_sender(0);
    start_sender(1);
    const SenderState before = read_senders();
    start_m();
    const int m_waits_now = m_waits();
    const SceUInt32 waiters_with_m = send_waiters();
    const int set = end_m_by_f();
    // M runs while the main thread joins, and leaves the pipe
    join_m();
    const SenderState after_leave = read_senders();
    PRINTF(fill, "%s: the fill", label);
    print_senders(label, "before M", before);
    PRINTF(m_waits_now, "%s: M waits", label);
    PRINTF(waiters_with_m, "%s: send waiters with M", label);
    PRINTF(set, "%s: the set of F", label);
    print_m(label);
    print_senders(label, "after M left", after_leave);
    drain_and_print(label);
    delete_objects();
}

// The first sender times out with M's node in the queue, and the test reads the second sender
static void head_times_out(void) {
    const char *const label = "head times out";
    create_objects();
    const int fill = fill_pipe();
    init_sender(0, FIRST_BYTE, FIRST_SIZE, HEAD_TIMEOUT_US);
    init_sender(1, SECOND_BYTE, SECOND_SIZE, WAIT_LIMIT);
    start_sender(0);
    start_sender(1);
    const int first_waits = sender_waits(0);
    const int second_waits = sender_waits(1);
    start_m();
    const int m_waits_now = m_waits();
    TEST_WAIT_FOR(senders[0].returned && senders[1].returned);
    const SenderState after_timeout = read_senders();
    const int m_waits_after = m_waits();
    const int set = end_m_by_f();
    join_m();
    join_sender(0);
    join_sender(1);
    SceSize size = NOT_DONE;
    sceClibMemset(drain_buf, 0xAA, sizeof(drain_buf));
    const int receive = sceKernelTryReceiveMsgPipe(pipe, drain_buf, FILL_SIZE + SECOND_SIZE, MSG_PIPE_MODE_FULL, &size);
    const int fill_ok = bytes_are(drain_buf, 0, FILL_SIZE, FILL_BYTE);
    const int second_ok = bytes_are(drain_buf, FILL_SIZE, SECOND_SIZE, SECOND_BYTE);
    PRINTF(fill, "%s: the fill", label);
    PRINTF(first_waits, "%s: sender 0 waits", label);
    PRINTF(second_waits, "%s: sender 1 waits", label);
    PRINTF(m_waits_now, "%s: M waits", label);
    PRINTF(senders[0].result, "%s: sender 0 result", label);
    PRINTF(senders[1].result, "%s: sender 1 result", label);
    print_senders(label, "after the timeout", after_timeout);
    PRINTF(m_waits_after, "%s: M still waits after the timeout", label);
    PRINTF(set, "%s: the set of F", label);
    print_m(label);
    PRINTF(receive, "%s: the try receive", label);
    PRINTF(size, "%s: the received size", label);
    PRINTF(fill_ok, "%s: the received bytes start with the fill", label);
    PRINTF(second_ok, "%s: the received bytes end with sender 1's bytes", label);
    delete_objects();
}

// A blocked receiver waits with M, F ends M, then a try send gives the receiver its bytes
static void receiver_waits(void) {
    const char *const label = "receiver";
    create_objects();
    start_r();
    const int r_waits_now = test_in_wait(r_thread, WAIT_TYPE_MSG_PIPE, pipe);
    start_m();
    const int m_waits_now = m_waits();
    const SceUInt32 waiters_with_m = receive_waiters();
    const int set = end_m_by_f();
    join_m();
    const int r_waits_after = test_in_wait(r_thread, WAIT_TYPE_MSG_PIPE, pipe);
    const SceSize moved_after = r_moved;
    const SceUInt32 waiters_after = receive_waiters();
    char bytes[sizeof(r_buf)];
    sceClibMemset(bytes, SECOND_BYTE, sizeof(bytes));
    SceSize sent = NOT_DONE;
    const int send = sceKernelTrySendMsgPipe(pipe, bytes, sizeof(bytes), MSG_PIPE_MODE_FULL, &sent);
    const SceSize moved_send = r_moved;
    test_join_thread(r_thread);
    PRINTF(r_waits_now, "%s: the receiver waits", label);
    PRINTF(m_waits_now, "%s: M waits", label);
    PRINTF(waiters_with_m, "%s: receive waiters with M", label);
    PRINTF(set, "%s: the set of F", label);
    print_m(label);
    PRINTF(r_waits_after, "%s: the receiver still waits after M left", label);
    PRINTF(moved_after, "%s: the receiver's size after M left", label);
    PRINTF(waiters_after, "%s: receive waiters after M left", label);
    PRINTF(send, "%s: the try send", label);
    PRINTF(sent, "%s: the sent size", label);
    PRINTF(moved_send, "%s: the receiver's size after the send", label);
    PRINTF(r_result, "%s: the receiver's result", label);
    PRINTF(bytes_are(r_buf, 0, sizeof(r_buf), SECOND_BYTE), "%s: the receiver got the bytes", label);
    delete_objects();
}

// M is the first node of the pipe's queue and the senders queue behind it
static void m_first(void) {
    const char *const label = "M first";
    create_objects();
    start_m();
    const int m_waits_now = m_waits();
    const int fill = fill_pipe();
    const int m_waits_after_fill = m_waits();
    init_sender(0, FIRST_BYTE, FIRST_SIZE, WAIT_LIMIT);
    init_sender(1, SECOND_BYTE, SECOND_SIZE, WAIT_LIMIT);
    start_sender(0);
    start_sender(1);
    const SenderState before = read_senders();
    const int set = end_m_by_f();
    join_m();
    const SenderState after_leave = read_senders();
    PRINTF(m_waits_now, "%s: M waits", label);
    PRINTF(fill, "%s: the fill", label);
    PRINTF(m_waits_after_fill, "%s: M still waits after the fill", label);
    print_senders(label, "before M left", before);
    PRINTF(set, "%s: the set of F", label);
    print_m(label);
    print_senders(label, "after M left", after_leave);
    drain_and_print(label);
    delete_objects();
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);

    senders_first();
    head_times_out();
    receiver_waits();
    m_first();

    test_exit();
    return 0;
}
