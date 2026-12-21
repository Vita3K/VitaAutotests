// How many DONT_WAIT receives can be pending at once on an empty message pipe, which tells how many
// threads the system uses for calls that don't wait. Each case makes a fresh blocker pipe and a
// fresh second pipe, then queues K DONT_WAIT FULL receives of 4 bytes on the blocker, with no
// timeout, for K = 7, 8 and 9. Each receive has its own buffer and size variable with static
// storage. The test prints how many of the calls returned 0, then waits until the blocker's info
// counts min(K, 8) waiting receivers and prints that count. Then it sends 4 bytes to the second
// pipe with a DONT_WAIT FULL send. In the case of 7 receives the test waits for the second pipe to
// hold the bytes and prints whether it does, before anything frees the blocker. After that every
// case cancels the blocker and prints how many receivers the cancel ended. The receives that were
// queued behind the first 8 start once the cancel freed threads, so the case of 9 waits until the
// blocker counts one waiting receiver and cancels again. The other cases cancel again at once.
// Every case then waits until the second pipe holds the 4 bytes and prints whether it does.
//
// On a PS Vita TV on firmware 3.65 every receive call returns 0, so the calls that returned 0 are
// 7, 8 and 9. The blocker counts 7 waiting receivers for K = 7, 8 for K = 8 and 8 for K = 9, so 8
// receives can wait at once. In the case of 7 the second pipe holds its bytes before the cancel,
// since one thread is still free. The first cancel ends 7, 8 and 8 receivers. The case of 9 then
// counts one more waiting receiver and its second cancel ends 1. The second cancels of the other
// cases end 0. Every second pipe holds its 4 bytes at the end.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAX_RECEIVES 9
// The most receives that can wait at once
#define EXPECTED_THREADS 8

static char bufs[MAX_RECEIVES][4];
static SceSize sizes[MAX_RECEIVES];
static const char piece[4] = { 'a', 'b', 'c', 'd' };
static SceSize send_size;

// Returns how many receivers wait on the pipe, or -1 if the info call fails
static int receivers_waiting(SceUID pipe) {
    SceKernelMppInfo info = { .size = sizeof(info) };
    return sceKernelGetMsgPipeInfo(pipe, &info) == 0 ? (int)info.numReceiveWaitThreads : -1;
}

// Returns how many bytes the pipe holds, or -1 if the info call fails
static int bytes_held(SceUID pipe) {
    SceKernelMppInfo info = { .size = sizeof(info) };
    return sceKernelGetMsgPipeInfo(pipe, &info) == 0 ? (int)(info.bufSize - info.freeSize) : -1;
}

// Cancels the pipe and returns how many receivers it ended
static int cancel_receivers(SceUID pipe) {
    int senders = -1;
    int receivers = -1;
    sceKernelCancelMsgPipe(pipe, &senders, &receivers);
    return receivers;
}

static void run_case(int k) {
    const int expected = k < EXPECTED_THREADS ? k : EXPECTED_THREADS;
    const SceUID blocker = sceKernelCreateMsgPipe("blocker", MSG_PIPE_TYPE_USER, 0, 0x1000, NULL);
    const SceUID second = sceKernelCreateMsgPipe("second", MSG_PIPE_TYPE_USER, 0, 0x1000, NULL);

    int queued = 0;
    for (int i = 0; i < k; i++) {
        sizes[i] = 0xDEAD;
        if (sceKernelReceiveMsgPipe(blocker, bufs[i], sizeof(bufs[i]), MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &sizes[i], NULL) == 0)
            queued++;
    }
    TEST_WAIT_FOR(receivers_waiting(blocker) >= expected);
    const int waiting = receivers_waiting(blocker);
    PRINTF(queued, "%d receives: the calls that returned 0", k);
    PRINTF(waiting, "%d receives: the receivers waiting", k);

    send_size = 0xDEAD;
    sceKernelSendMsgPipe(second, (void *)piece, sizeof(piece), MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &send_size, NULL);
    if (k < EXPECTED_THREADS) {
        TEST_WAIT_FOR(bytes_held(second) == 4);
        PRINTF(bytes_held(second) == 4, "%d receives: the second pipe holds the bytes before the cancel", k);
    }

    const int first_cancel = cancel_receivers(blocker);
    int second_cancel = 0;
    if (k > EXPECTED_THREADS) {
        TEST_WAIT_FOR(receivers_waiting(blocker) == k - EXPECTED_THREADS);
    }
    second_cancel = cancel_receivers(blocker);
    TEST_WAIT_FOR(bytes_held(second) == 4);
    PRINTF(first_cancel, "%d receives: the receivers the first cancel ended", k);
    PRINTF(second_cancel, "%d receives: the receivers the second cancel ended", k);
    PRINTF(bytes_held(second) == 4, "%d receives: the second pipe holds the bytes at the end", k);

    sceKernelDeleteMsgPipe(blocker);
    sceKernelDeleteMsgPipe(second);
}

int main(void) {
    run_case(7);
    run_case(8);
    run_case(9);
    test_exit();
    return 0;
}
