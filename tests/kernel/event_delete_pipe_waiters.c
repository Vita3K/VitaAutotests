// What sceKernelDeleteMsgPipe does to every kind of waiter on the pipe at once. Every thread runs
// on core 0, the waiters at 0xB0 below the main thread at 0x60, so a waiter that the delete woke
// can't run before the main thread blocks in a join. The main thread reads whether each waiter
// still waits right after the delete, and prints after the joins. The cases:
// - receiver: R blocks in a receive of the empty pipe, P waits with sceKernelWaitEvent for A on the
//   pipe, a bit nothing sets, and M waits with OR on the pipe (0x1) and an unset simple event F.
//   Then the pipe is deleted.
// - sender: the pipe gets up to 1024 try sends of 4 bytes, S blocks in a send, P waits for A on the
//   pipe, and M waits with OR on the pipe (0x2, which only a receive sets) and F. Then the pipe is
//   deleted.
// Each case prints the delete's result and whether R or S, P and M still wait right after it. After
// the joins it prints the result and moved size of R or S, P's result, output pattern and user
// data, M's call, and M's entry 0 (is for the pipe, result, bits and user data).
//
// On a PS Vita TV on firmware 3.65 the delete ends every wait on the pipe, the blocked receive or
// send too, with 0x80028006 and nothing moved. P gets the bits 0x10 and user data 0. M's call
// returns 1, with its entry for the pipe holding 0x80028006, bits 0x10 and user data 0.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
#define MULTI_EVENTS_WAIT_ID ((SceUID)0x80000000)
#define NOT_DONE 0xDEAD

// Each wait gets three times the test's wait limit, so a wait that stays queued still ends
#define WAIT_LIMIT (3 * TEST_WAIT_US)

// The size of the test pipes
#define PIPE_BUF_SIZE 0x100

static SceUID pipe;
static SceUID f_event;
// The bit M waits for on the pipe
static SceUInt32 m_pipe_bit;

static const char message[4] = { 1, 2, 3, 4 };

// What the transfer thread, R or S, gets back
static volatile int x_returned;
static int x_result;
static char x_buf[4];
static SceSize x_moved;

// What the plain event waiter P gets back
static volatile int p_returned;
static int p_result;
static SceUInt32 p_bits;
static SceUInt64 p_user_data;

// What the multiple waiter M waits for and gets back
static WaitEvent m_events[2];
static ResultEvent m_results[2];
static volatile int m_returned;
static int m_result;

// Receives 4 bytes from the pipe, with the wait limit as its timeout
static int receiver(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = WAIT_LIMIT;
    x_result = sceKernelReceiveMsgPipe(pipe, x_buf, sizeof(x_buf), MSG_PIPE_MODE_FULL, &x_moved, &timeout);
    x_returned = 1;
    return 0;
}

// Sends 4 bytes to the pipe, with the wait limit as its timeout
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
    p_result = sceKernelWaitEvent(pipe, EVENT_BIT_A, &p_bits, &p_user_data, &timeout);
    p_returned = 1;
    return 0;
}

// Waits with OR for a bit of the pipe and for A of F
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
    x_result = NOT_DONE;
    x_moved = NOT_DONE;
    sceClibMemset(x_buf, 0xAA, sizeof(x_buf));
    const SceUID thread = start_waiter(name, entry);
    TEST_WAIT_FOR(test_in_wait(thread, WAIT_TYPE_MSG_PIPE, pipe) || x_returned);
    return thread;
}

// Starts P, and returns once it waits on the pipe or has returned
static SceUID start_plain(void) {
    p_returned = 0;
    p_result = NOT_DONE;
    p_bits = 0xAAAAAAAA;
    p_user_data = 0xAAAAAAAAAAAAAAAAULL;
    const SceUID thread = start_waiter("plain", plain_waiter);
    TEST_WAIT_FOR(test_in_wait(thread, WAIT_TYPE_EVENT, pipe) || p_returned);
    return thread;
}

// Starts M, and returns once it is in its multiple wait or has returned
static SceUID start_multi(void) {
    m_returned = 0;
    m_result = NOT_DONE;
    sceClibMemset(m_results, 0xAA, sizeof(m_results));
    m_events[0] = (WaitEvent){ pipe, m_pipe_bit };
    m_events[1] = (WaitEvent){ f_event, EVENT_BIT_A };
    const SceUID thread = start_waiter("multi", multi_waiter);
    TEST_WAIT_FOR(test_in_wait(thread, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID) || m_returned);
    return thread;
}

// Creates an empty message pipe of the test size, and the unset simple event F
static void create_objects(void) {
    pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, PIPE_BUF_SIZE, NULL);
    f_event = sceKernelCreateSimpleEvent("f", EVENT_ATTR_MANUAL_RESET, 0, NULL);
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

// Prints what P and M got back, with the label of the case
static void print_p_and_m(const char *label) {
    PRINTF(p_result, "%s: P's wait", label);
    PRINTF(p_bits, "%s: P's output pattern", label);
    PRINTF((int)p_user_data, "%s: P's user data low half", label);
    PRINTF((int)(p_user_data >> 32), "%s: P's user data high half", label);
    PRINTF(m_result, "%s: M's call", label);
    PRINTF(m_results[0].eventId == pipe, "%s: M's entry 0 is for the pipe", label);
    PRINTF(m_results[0].result, "%s: M's entry 0 result", label);
    PRINTF(m_results[0].resultPattern, "%s: M's entry 0 bits", label);
    PRINTF((int)m_results[0].userData, "%s: M's entry 0 user data low half", label);
    PRINTF((int)(m_results[0].userData >> 32), "%s: M's entry 0 user data high half", label);
}

// The delete of an empty pipe with a blocked receiver, an event waiter and a multiple waiter
static void receiver_case(void) {
    m_pipe_bit = EVENT_IN;
    create_objects();
    const SceUID r = start_transfer("receiver", receiver);
    const SceUID p = start_plain();
    const SceUID m = start_multi();
    const int delete_result = sceKernelDeleteMsgPipe(pipe);
    const int r_waits = test_in_wait(r, WAIT_TYPE_MSG_PIPE, pipe);
    const int p_waits = test_in_wait(p, WAIT_TYPE_EVENT, pipe);
    const int m_waits = test_in_wait(m, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID);
    test_join_thread(r);
    test_join_thread(p);
    test_join_thread(m);
    sceKernelDeleteSimpleEvent(f_event);
    PRINT("receiver: the delete", delete_result);
    PRINT("receiver: R still receives after the delete", r_waits);
    PRINT("receiver: P still waits after the delete", p_waits);
    PRINT("receiver: M still waits after the delete", m_waits);
    PRINT("receiver: R's receive", x_result);
    PRINT("receiver: R's moved size", x_moved);
    print_p_and_m("receiver");
}

// The delete of a full pipe with a blocked sender, an event waiter and a multiple waiter
static void sender_case(void) {
    m_pipe_bit = EVENT_OUT;
    create_objects();
    const int filled = fill_pipe();
    const SceUID s = start_transfer("sender", sender);
    const SceUID p = start_plain();
    const SceUID m = start_multi();
    const int delete_result = sceKernelDeleteMsgPipe(pipe);
    const int s_waits = test_in_wait(s, WAIT_TYPE_MSG_PIPE, pipe);
    const int p_waits = test_in_wait(p, WAIT_TYPE_EVENT, pipe);
    const int m_waits = test_in_wait(m, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID);
    test_join_thread(s);
    test_join_thread(p);
    test_join_thread(m);
    sceKernelDeleteSimpleEvent(f_event);
    PRINT("sender: a try send was refused", filled);
    PRINT("sender: the delete", delete_result);
    PRINT("sender: S still sends after the delete", s_waits);
    PRINT("sender: P still waits after the delete", p_waits);
    PRINT("sender: M still waits after the delete", m_waits);
    PRINT("sender: S's send", x_result);
    PRINT("sender: S's moved size", x_moved);
    print_p_and_m("sender");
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
