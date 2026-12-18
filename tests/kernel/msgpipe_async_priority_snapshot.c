// At which priority a message pipe receive that doesn't wait queues, when the caller changes its
// priority between two of them. The main thread makes a DONT_WAIT FULL receive of 4 at one priority,
// changes its own priority, and makes a second DONT_WAIT FULL receive of 4 into another buffer, both
// on an empty pipe. It then sends 4 bytes with a blocking send, which only one of the two receives
// can take. The test prints which buffer got the bytes. It does that with the pipe queueing
// receivers by priority, the low priority receive first and then the high priority one, then the
// other way round, and with a pipe that queues receivers in call order. A last case puts a thread
// that waits in an ordinary receive at a priority between the two, and sends 4 bytes three times to
// see in which order the three receives get them. What is left waiting at the end is ended with a
// cancel of the pipe, and the test waits for the cancel's error event.
//
// On a PS Vita TV on firmware 3.65 a receive that doesn't wait queues at the priority its caller
// had when it made the call. Each of these receives returns 0 and stays queued, and the sends and
// the cancel's error event also return 0. With the priority order the second receive of the first
// case, made at the higher priority, gets the bytes, and the first receive of the second case
// does. With the call order the first receive gets them. In the last case the receives get the
// bytes in the order of their priorities, the high priority DONT_WAIT receive, then the ordinary
// receive, then the low priority DONT_WAIT receive, and the ordinary receive returns 0.
//
// A second part checks whether the priority is the caller's at the call or at the time a background
// worker takes the receive. 8 DONT_WAIT FULL receives of 4 wait on a blocker pipe, so every worker
// is busy. A thread waits in an ordinary receive at the middle priority on a pipe that queues
// receivers by priority. The main thread, at the high priority, makes a DONT_WAIT FULL receive of 4
// on that pipe, which stays queued, changes its own priority to the low one, then sends 4 bytes to
// the blocker pipe so one worker is free and takes the queued receive. Once two receivers wait on
// the pipe, 4 bytes are sent to it, and the test prints which of the two got them.
//
// On a PS Vita TV on firmware 3.65 the receive queued while the workers are busy keeps the priority
// of the call too: it gets the bytes before the middle receive, which the cancel ends with
// 0x80028007.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define LOW_PRIORITY 0xA0
#define MIDDLE_PRIORITY 0x90
#define HIGH_PRIORITY 0x80
#define ERROR_BIT 0x10
#define WORKERS 8
// What a step prints when the step before it failed, so it didn't run
#define NOT_RUN 0xDEAD

static SceUID pipe;
static char buf_a[4], buf_b[4];
static SceSize size_a, size_b;
static volatile int n_result = 0xDEAD;
static char n_buf[4];
static char blocker_bufs[WORKERS][4];

static int waiting_receivers(void) {
    SceKernelMppInfo info = { .size = sizeof(info) };
    if (sceKernelGetMsgPipeInfo(pipe, &info) < 0)
        return -1;
    return info.numReceiveWaitThreads;
}

static int wait_for_receivers(int count) {
    TEST_WAIT_FOR(waiting_receivers() == count);
    return waiting_receivers() == count;
}

static int n_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceSize size;
    SceUInt32 timeout = 3 * TEST_WAIT_US;
    n_result = sceKernelReceiveMsgPipe(pipe, n_buf, sizeof(n_buf), MSG_PIPE_MODE_FULL, &size, &timeout);
    return 0;
}

static int send_four(const char *bytes) {
    SceSize size;
    SceUInt32 timeout = TEST_WAIT_US;
    return sceKernelSendMsgPipe(pipe, (void *)bytes, 4, MSG_PIPE_MODE_FULL, &size, &timeout);
}

static int receivers_of(SceUID of) {
    SceKernelMppInfo info = { .size = sizeof(info) };
    if (sceKernelGetMsgPipeInfo(of, &info) < 0)
        return -1;
    return info.numReceiveWaitThreads;
}

// Ends what still waits and waits for the error event of the cancel
static int cancel_and_wait(void) {
    SceUInt32 pattern = 0, timeout = TEST_WAIT_US;
    SceUInt64 user_data;
    sceKernelCancelMsgPipe(pipe, NULL, NULL);
    return sceKernelWaitEvent(pipe, ERROR_BIT, &pattern, &user_data, &timeout);
}

static int got(const char *buf, const char *bytes) {
    return sceClibMemcmp(buf, bytes, 4) == 0;
}

// Two DONT_WAIT receives, the first made at first_priority and the second at second_priority
static void two_receives(const char *name, int attr, int first_priority, int second_priority) {
    sceClibMemset(buf_a, 0, sizeof(buf_a));
    sceClibMemset(buf_b, 0, sizeof(buf_b));
    pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, attr, 0x1000, NULL);
    sceKernelChangeThreadPriority(0, first_priority);
    const int first = sceKernelReceiveMsgPipe(pipe, buf_a, 4, MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &size_a, NULL);
    // Each wait and send only runs once the step before it worked, so a run where they fail ends soon
    const int first_waits = first == 0 && wait_for_receivers(1);
    sceKernelChangeThreadPriority(0, second_priority);
    const int second = sceKernelReceiveMsgPipe(pipe, buf_b, 4, MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &size_b, NULL);
    const int both_wait = first_waits && second == 0 && wait_for_receivers(2);
    const int send = both_wait ? send_four("wxyz") : NOT_RUN;
    const int one_left = send == 0 && wait_for_receivers(1);
    const int first_got = got(buf_a, "wxyz");
    const int second_got = got(buf_b, "wxyz");
    const int cancel = one_left ? cancel_and_wait() : NOT_RUN;
    sceKernelDeleteMsgPipe(pipe);

    PRINTF(first, "%s: the first receive", name);
    PRINTF(first_waits, "%s: one receive waits", name);
    PRINTF(second, "%s: the second receive", name);
    PRINTF(both_wait, "%s: two receives wait", name);
    PRINTF(send, "%s: the send", name);
    PRINTF(one_left, "%s: one receive is left", name);
    PRINTF(first_got, "%s: the first receive's buffer got the bytes", name);
    PRINTF(second_got, "%s: the second receive's buffer got the bytes", name);
    PRINTF(cancel, "%s: the cancel's error event", name);
}

// A DONT_WAIT receive made at the high priority while every worker is busy, and taken by a worker
// after its caller changed to the low priority, against an ordinary receive at the middle one
static void queued_while_busy(void) {
    sceClibMemset(buf_a, 0, sizeof(buf_a));
    sceClibMemset(n_buf, 0, sizeof(n_buf));
    n_result = 0xDEAD;
    sceKernelChangeThreadPriority(0, HIGH_PRIORITY);
    const SceUID blocker = sceKernelCreateMsgPipe("blocker", MSG_PIPE_TYPE_USER, 0, 0x1000, NULL);
    int blockers = 0;
    for (int i = 0; i < WORKERS; i++)
        blockers += sceKernelReceiveMsgPipe(blocker, blocker_bufs[i], 4, MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, NULL, NULL) == 0;
    if (blockers == WORKERS)
        TEST_WAIT_FOR(receivers_of(blocker) == WORKERS);
    const int busy = receivers_of(blocker) == WORKERS;

    pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, MSG_PIPE_ATTR_RECEIVE_PRIO, 0x1000, NULL);
    const SceUID n = sceKernelCreateThread("n", n_entry, MIDDLE_PRIORITY, 0x4000, 0, 0, NULL);
    sceKernelStartThread(n, 0, NULL);
    const int middle_waits = wait_for_receivers(1);
    const int queued = sceKernelReceiveMsgPipe(pipe, buf_a, 4, MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &size_a, NULL);
    const int still_one = waiting_receivers() == 1;
    sceKernelChangeThreadPriority(0, LOW_PRIORITY);
    SceSize size;
    SceUInt32 timeout = TEST_WAIT_US;
    const int freed = busy ? sceKernelSendMsgPipe(blocker, (void *)"free", 4, MSG_PIPE_MODE_FULL, &size, &timeout) : NOT_RUN;
    const int both_wait = middle_waits && queued == 0 && freed == 0 && wait_for_receivers(2);
    const int send = both_wait ? send_four("qrst") : NOT_RUN;
    const int one_left = send == 0 && wait_for_receivers(1);
    const int queued_got = got(buf_a, "qrst");
    const int middle_got = got(n_buf, "qrst");
    const int cancel = one_left ? cancel_and_wait() : NOT_RUN;
    // The middle receive still waits when the steps before the cancel failed
    if (!one_left)
        sceKernelCancelMsgPipe(pipe, NULL, NULL);
    test_join_thread(n);
    sceKernelDeleteMsgPipe(pipe);
    sceKernelCancelMsgPipe(blocker, NULL, NULL);
    sceKernelDeleteMsgPipe(blocker);

    PRINT("workers busy: the blocker receives that returned 0", blockers);
    PRINT("workers busy: every blocker receive waits", busy);
    PRINT("workers busy: the middle receive waits", middle_waits);
    PRINT("workers busy: the queued receive", queued);
    PRINT("workers busy: only the middle receive waits after it", still_one);
    PRINT("workers busy: the send that frees a worker", freed);
    PRINT("workers busy: two receives wait", both_wait);
    PRINT("workers busy: the send", send);
    PRINT("workers busy: one receive is left", one_left);
    PRINT("workers busy: the queued receive's buffer got the bytes", queued_got);
    PRINT("workers busy: the middle receive got the bytes", middle_got);
    PRINT("workers busy: the cancel's error event", cancel);
    PRINT("workers busy: the middle receive's result", n_result);
}

int main(void) {
    two_receives("priority order, low then high", MSG_PIPE_ATTR_RECEIVE_PRIO, LOW_PRIORITY, HIGH_PRIORITY);
    two_receives("priority order, high then low", MSG_PIPE_ATTR_RECEIVE_PRIO, HIGH_PRIORITY, LOW_PRIORITY);
    two_receives("call order, low then high", 0, LOW_PRIORITY, HIGH_PRIORITY);

    // A DONT_WAIT receive at the low priority, a thread at the middle one in an ordinary receive,
    // and a DONT_WAIT receive at the high one, on a pipe that queues receivers by priority
    sceClibMemset(buf_a, 0, sizeof(buf_a));
    sceClibMemset(buf_b, 0, sizeof(buf_b));
    sceClibMemset(n_buf, 0, sizeof(n_buf));
    pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, MSG_PIPE_ATTR_RECEIVE_PRIO, 0x1000, NULL);
    sceKernelChangeThreadPriority(0, LOW_PRIORITY);
    const int low = sceKernelReceiveMsgPipe(pipe, buf_a, 4, MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &size_a, NULL);
    const int low_waits = low == 0 && wait_for_receivers(1);
    const SceUID n = sceKernelCreateThread("n", n_entry, MIDDLE_PRIORITY, 0x4000, 0, 0, NULL);
    sceKernelStartThread(n, 0, NULL);
    const int middle_waits = low_waits && wait_for_receivers(2);
    sceKernelChangeThreadPriority(0, HIGH_PRIORITY);
    const int high = sceKernelReceiveMsgPipe(pipe, buf_b, 4, MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &size_b, NULL);
    const int high_waits = middle_waits && high == 0 && wait_for_receivers(3);

    const int send1 = high_waits ? send_four("1111") : NOT_RUN;
    const int left1 = send1 == 0 && wait_for_receivers(2);
    const int high_got1 = got(buf_b, "1111");
    const int middle_got1 = got(n_buf, "1111");
    const int low_got1 = got(buf_a, "1111");
    const int send2 = left1 ? send_four("2222") : NOT_RUN;
    const int left2 = send2 == 0 && wait_for_receivers(1);
    const int middle_got2 = got(n_buf, "2222");
    const int low_got2 = got(buf_a, "2222");
    const int send3 = left2 ? send_four("3333") : NOT_RUN;
    const int left3 = send3 == 0 && wait_for_receivers(0);
    const int low_got3 = got(buf_a, "3333");
    // The middle receive may still wait when a step before the last one failed
    if (!left3)
        sceKernelCancelMsgPipe(pipe, NULL, NULL);
    test_join_thread(n);
    sceKernelDeleteMsgPipe(pipe);

    PRINT("three receives, the low one waits", low_waits);
    PRINT("the middle one waits", middle_waits);
    PRINT("the high one waits", high_waits);
    PRINT("first send", send1);
    PRINT("two receives are left", left1);
    PRINT("first send, the high receive's buffer got the bytes", high_got1);
    PRINT("first send, the middle receive got the bytes", middle_got1);
    PRINT("first send, the low receive's buffer got the bytes", low_got1);
    PRINT("second send", send2);
    PRINT("one receive is left", left2);
    PRINT("second send, the middle receive got the bytes", middle_got2);
    PRINT("second send, the low receive's buffer got the bytes", low_got2);
    PRINT("third send", send3);
    PRINT("no receive is left", left3);
    PRINT("third send, the low receive's buffer got the bytes", low_got3);
    PRINT("the middle receive's result", n_result);

    queued_while_busy();
    test_exit();
    return 0;
}
