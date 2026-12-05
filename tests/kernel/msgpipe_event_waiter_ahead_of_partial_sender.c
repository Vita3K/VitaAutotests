// Where a new message pipe send queues when an event waiter is at the front of the queue and a
// send that may hold part of its bytes is behind it. This is the sender side of
// msgpipe_event_waiter_ahead_of_partial. The pipe has attr 0x1, which queues senders by priority,
// and 4096 bytes. Every thread runs on core 0, the main thread at 0x60 and the others below or
// above it, so a woken sender only runs when the main thread blocks. The main thread fills the pipe
// with '.' bytes, and S1, at 0xA0, waits for a FULL send of "abcd". A blocking receive of 2 frees
// part of the room, which is not enough for S1, and the test looks at S1's size. Then E, at 0x50,
// waits with sceKernelWaitEvent on the pipe for the error bit 0x10, which nothing posts until the
// end. Then S2, at 0x80, waits for a FULL send of "wxyz". The test prints whether each thread
// waits and the pipe's info at each step. Then a second blocking receive of 2 makes 4 bytes of
// room, so only the sender at the head of the queue fits. Which sender that is shows whether S2
// went in front of S1 by priority or behind it. A third receive of 4 serves the other sender.
// Then a receive of 4088 takes the '.' bytes and a receive of 8 takes the
// letters, in the order the senders were served. Last, a try receive on the empty pipe fails and
// posts the error bit for E. Only blocking receives run while a sender waits.
//
// On a PS Vita TV on firmware 3.65 S1 holds none of its bytes while it waits, and S2 goes in front
// of it: the letters come out as "wxyzabcd". The pipe info counts E with the waiting senders, 3 while
// all three wait.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

// Sender queue by priority, in the pipe's attr
#ifndef MSG_PIPE_ATTR_SEND_PRIO
#define MSG_PIPE_ATTR_SEND_PRIO 0x1
#endif

#define CAPACITY 4096
#define MAIN_PRIORITY 0x60
#define E_PRIORITY 0x50
#define S1_PRIORITY 0xA0
#define S2_PRIORITY 0x80
#define ERROR_BIT 0x10
#define LONG_TIMEOUT (3 * TEST_WAIT_US)
#define NOT_DONE 0xDEAD

static SceUID pipe;
static SceUID s1, s2, e;
static volatile int s1_done, s2_done, e_done;
static volatile int s1_result = NOT_DONE, s2_result = NOT_DONE, e_result = NOT_DONE;
static volatile SceSize s1_size = NOT_DONE, s2_size = NOT_DONE;
static SceUInt32 e_bits = NOT_DONE;
static SceUInt64 e_user_data;
static char fill[CAPACITY], received[CAPACITY + 4];

static int s1_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt timeout = LONG_TIMEOUT;
    s1_result = sceKernelSendMsgPipe(pipe, (void *)"abcd", 4, MSG_PIPE_MODE_FULL, (SceSize *)&s1_size, &timeout);
    __atomic_store_n(&s1_done, 1, __ATOMIC_RELEASE);
    return 0;
}

static int s2_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt timeout = LONG_TIMEOUT;
    s2_result = sceKernelSendMsgPipe(pipe, (void *)"wxyz", 4, MSG_PIPE_MODE_FULL, (SceSize *)&s2_size, &timeout);
    __atomic_store_n(&s2_done, 1, __ATOMIC_RELEASE);
    return 0;
}

static int e_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = LONG_TIMEOUT;
    e_result = sceKernelWaitEvent(pipe, ERROR_BIT, &e_bits, &e_user_data, &timeout);
    __atomic_store_n(&e_done, 1, __ATOMIC_RELEASE);
    return 0;
}

// Starts entry on core 0 at priority and waits until it waits
static SceUID start(SceKernelThreadEntry entry, int priority) {
    const SceUID thread = sceKernelCreateThread("thread", entry, priority, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(thread, 0, NULL);
    test_wait_until_waiting(thread);
    return thread;
}

// Returns whether thread was started and waits with type on the pipe
static int waits(SceUID thread, SceUInt32 type) {
    return thread != 0 && test_in_wait(thread, type, pipe);
}

// What the test sees of the threads and the pipe at one step
typedef struct Seen {
    int s1_done, s2_done, s1_waits, s2_waits, e_waits;
    int s1_size, s2_size;
    SceKernelMppInfo info;
} Seen;

// Reads the state of the threads and the pipe
static Seen look(void) {
    Seen seen = { .info = { .size = sizeof(SceKernelMppInfo) } };
    seen.s1_done = __atomic_load_n(&s1_done, __ATOMIC_ACQUIRE);
    seen.s2_done = __atomic_load_n(&s2_done, __ATOMIC_ACQUIRE);
    seen.s1_waits = waits(s1, WAIT_TYPE_MSG_PIPE);
    seen.s2_waits = waits(s2, WAIT_TYPE_MSG_PIPE);
    seen.e_waits = waits(e, WAIT_TYPE_EVENT);
    seen.s1_size = s1_size;
    seen.s2_size = s2_size;
    sceKernelGetMsgPipeInfo(pipe, &seen.info);
    return seen;
}

// Prints what look() read, under the step's name
static void print_seen(const char *step, const Seen *seen) {
    PRINTF(seen->s1_done, "%s: S1 is done", step);
    PRINTF(seen->s1_waits, "%s: S1 waits", step);
    PRINTF(seen->s1_size, "%s: S1's size", step);
    PRINTF(seen->s2_done, "%s: S2 is done", step);
    PRINTF(seen->s2_waits, "%s: S2 waits", step);
    PRINTF(seen->s2_size, "%s: S2's size", step);
    PRINTF(seen->e_waits, "%s: E waits", step);
    PRINTF(seen->info.attr, "%s: the attr", step);
    PRINTF(seen->info.freeSize, "%s: the free size", step);
    PRINTF(seen->info.numSendWaitThreads, "%s: the waiting senders", step);
    PRINTF(seen->info.numReceiveWaitThreads, "%s: the waiting receivers", step);
}

// The result and size of a receive
typedef struct Receive {
    int result;
    SceSize size;
} Receive;

// A blocking FULL receive of size bytes into received, which the ring holds
static Receive receive(SceSize size) {
    Receive r = { NOT_DONE, NOT_DONE };
    SceUInt32 timeout = TEST_WAIT_US;
    sceClibMemset(received, '#', sizeof(received));
    r.result = sceKernelReceiveMsgPipe(pipe, received, size, MSG_PIPE_MODE_FULL, &r.size, &timeout);
    return r;
}

// Prints a receive's result and size under its name
static void print_receive(const char *name, const Receive *r) {
    PRINTF(r->result, "%s: the result", name);
    PRINTF(r->size, "%s: the size", name);
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);

    pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, MSG_PIPE_ATTR_SEND_PRIO, CAPACITY, NULL);

    // Fill the pipe, so S1 blocks
    sceClibMemset(fill, '.', sizeof(fill));
    SceSize filled = NOT_DONE;
    SceUInt32 fill_timeout = TEST_WAIT_US;
    const int fill_result = sceKernelSendMsgPipe(pipe, fill, CAPACITY, MSG_PIPE_MODE_FULL, &filled, &fill_timeout);

    s1 = start(s1_entry, S1_PRIORITY);
    const Seen s1_waiting = look();

    // Frees 2 of the 4 bytes S1 needs
    const Receive first = receive(2);
    const Seen after_first = look();

    e = start(e_entry, E_PRIORITY);
    s2 = start(s2_entry, S2_PRIORITY);
    const Seen all_wait = look();

    // Frees 2 more, so 4 bytes of room, enough for one sender
    const Receive second = receive(2);
    TEST_WAIT_FOR(__atomic_load_n(&s1_done, __ATOMIC_ACQUIRE) || __atomic_load_n(&s2_done, __ATOMIC_ACQUIRE));
    const Seen after_second = look();

    // Frees 4 more, which the other sender takes
    const Receive third = receive(4);
    TEST_WAIT_FOR(__atomic_load_n(&s1_done, __ATOMIC_ACQUIRE) && __atomic_load_n(&s2_done, __ATOMIC_ACQUIRE));
    const Seen after_third = look();

    // The '.' bytes first, then the letters of both senders in the order they were served
    const Receive dots = receive(CAPACITY - 8);
    int not_dots = 0;
    for (SceSize i = 0; i < CAPACITY - 8; i++)
        not_dots += received[i] != '.';
    const Receive letters = receive(8);
    received[8] = '\0';
    char order[16];
    sceClibStrncpy(order, received, sizeof(order));
    const Seen after_all = look();

    // A try receive on the empty pipe fails, which posts the error bit E waits for
    char none[4];
    const int failed_receive = sceKernelTryReceiveMsgPipe(pipe, none, 4, MSG_PIPE_MODE_FULL, NULL);
    TEST_WAIT_FOR(__atomic_load_n(&e_done, __ATOMIC_ACQUIRE));
    // Ends a wait that still goes on, if any, so the joins return
    sceKernelCancelMsgPipe(pipe, NULL, NULL);
    test_join_thread(s1);
    test_join_thread(s2);
    test_join_thread(e);
    sceKernelDeleteMsgPipe(pipe);

    PRINT("the fill send's result", fill_result);
    PRINT("the fill send's size", filled);
    print_seen("S1 waits on the full pipe", &s1_waiting);
    print_receive("the first receive of 2", &first);
    print_seen("after the first receive", &after_first);
    print_seen("E and S2 wait", &all_wait);
    print_receive("the second receive of 2", &second);
    print_seen("after the second receive", &after_second);
    print_receive("the third receive of 4", &third);
    print_seen("after the third receive", &after_third);
    print_receive("the receive of the '.' bytes", &dots);
    PRINT("bytes other than '.' in them", not_dots);
    print_receive("the receive of the letters", &letters);
    PRINTF(0, "the letters, in the order received: %s", order);
    print_seen("after all receives", &after_all);
    PRINT("S1's result", s1_result);
    PRINT("S1's size", s1_size);
    PRINT("S2's result", s2_result);
    PRINT("S2's size", s2_size);
    PRINT("the failed try receive", failed_receive);
    PRINT("E's result", e_result);
    PRINT("E's bits", e_bits);
    PRINT("E's user data, low half", (SceUInt32)e_user_data);
    PRINT("E's user data, high half", (SceUInt32)(e_user_data >> 32));
    test_exit();
    return 0;
}
