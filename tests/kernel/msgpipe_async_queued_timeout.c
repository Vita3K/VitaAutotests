// When the timeout of a DONT_WAIT receive starts counting if the call has to wait in a queue first.
// The test queues 8 DONT_WAIT FULL receives of 4 bytes on an empty blocker pipe and waits until the
// blocker's info counts 8 waiting receivers. Then it makes one more DONT_WAIT FULL receive on a
// second, empty pipe with a timeout of 600 ms, which has no thread to run on. The test holds for
// 1.5 s with a delay, so the timeout would be over by then if it counted from the call. It polls the
// second pipe for the error event bit 0x10 and prints the result, cancels the blocker, and waits up
// to 5 s for the error event of the second pipe. It prints the wait's result, the event's bits, both
// halves of its user data, and whether the time from the cancel to the event was above 300 ms and
// whether it was below 1200 ms. Above 300 ms means the timeout counted from the moment the receive
// got a thread. Below 300 ms means it counted from the call.
//
// On a PS Vita TV on firmware 3.65 the timeout counts from the moment the receive gets a thread.
// All 8 blocker receives return 0 and the blocker's info counts 8 waiting receivers. The receive on
// the second pipe returns 0 too. After the 1.5 s hold the poll for the error event returns
// 0x80028202 and the blocker still has 8 waiting receivers. The cancel returns 0 and ends 8
// receivers. The wait for the error event then returns 0 with the bits 0x10, the low half of the
// user data 0x80028005 and the high half 0xFFFFFFFF. The time from the cancel to the event is
// above 300 ms and below 1200 ms.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define BLOCKERS 8
#define EVENT_ERROR 0x10
#define RECEIVE_TIMEOUT_US 600000
#define HOLD_US 1500000
#define ABOVE_US 300000
#define BELOW_US 1200000

static char bufs[BLOCKERS][4];
static SceSize sizes[BLOCKERS];
static char late_buf[4];
static SceSize late_size;
static SceUInt32 late_timeout;

// Returns how many receivers wait on the pipe, or -1 if the info call fails
static int receivers_waiting(SceUID pipe) {
    SceKernelMppInfo info = { .size = sizeof(info) };
    return sceKernelGetMsgPipeInfo(pipe, &info) == 0 ? (int)info.numReceiveWaitThreads : -1;
}

int main(void) {
    const SceUID blocker = sceKernelCreateMsgPipe("blocker", MSG_PIPE_TYPE_USER, 0, 0x1000, NULL);
    const SceUID second = sceKernelCreateMsgPipe("second", MSG_PIPE_TYPE_USER, 0, 0x1000, NULL);

    int queued = 0;
    for (int i = 0; i < BLOCKERS; i++) {
        sizes[i] = 0xDEAD;
        if (sceKernelReceiveMsgPipe(blocker, bufs[i], sizeof(bufs[i]), MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &sizes[i], NULL) == 0)
            queued++;
    }
    TEST_WAIT_FOR(receivers_waiting(blocker) >= BLOCKERS);
    const int waiting = receivers_waiting(blocker);

    late_size = 0xDEAD;
    late_timeout = RECEIVE_TIMEOUT_US;
    const int late_result = sceKernelReceiveMsgPipe(second, late_buf, sizeof(late_buf), MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &late_size, &late_timeout);

    // The hold is long on purpose, a timeout counted from the call would end in it
    sceKernelDelayThread(HOLD_US);
    SceUInt32 pattern = 0xDEAD;
    SceUInt64 user_data = 0xDEADDEADDEADDEADull;
    const int poll_result = sceKernelPollEvent(second, EVENT_ERROR, &pattern, &user_data);
    const int waiting_after_hold = receivers_waiting(blocker);

    int senders = -1;
    int receivers = -1;
    const SceInt64 cancel_time = sceKernelGetSystemTimeWide();
    const int cancel_result = sceKernelCancelMsgPipe(blocker, &senders, &receivers);

    pattern = 0xDEAD;
    user_data = 0xDEADDEADDEADDEADull;
    SceUInt32 wait_timeout = TEST_WAIT_US * 2;
    const int wait_result = sceKernelWaitEvent(second, EVENT_ERROR, &pattern, &user_data, &wait_timeout);
    const SceInt64 elapsed = sceKernelGetSystemTimeWide() - cancel_time;

    PRINT("blocker receives that returned 0", queued);
    PRINT("receivers waiting on the blocker", waiting);
    PRINT("the receive with a timeout, DONT_WAIT", late_result);
    PRINT("receivers still waiting on the blocker after the hold", waiting_after_hold);
    PRINT("poll for the error event after the hold", poll_result);
    PRINT("cancel the blocker", cancel_result);
    PRINT("the receivers the cancel ended", receivers);
    PRINT("wait for the error event", wait_result);
    PRINT("the event's bits", pattern);
    PRINT("the low half of its user data", (int)(user_data & 0xFFFFFFFF));
    PRINT("the high half of its user data", (int)(user_data >> 32));
    PRINT("time from the cancel to the event above 300 ms", elapsed > ABOVE_US);
    PRINT("time from the cancel to the event below 1200 ms", elapsed < BELOW_US);

    sceKernelDeleteMsgPipe(blocker);
    sceKernelDeleteMsgPipe(second);
    test_exit();
    return 0;
}
