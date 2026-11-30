// Whether a failed DONT_WAIT FULL receive at the pending limit keeps using one of the process's
// async slots. msgpipe_async_pending_limit shows the first round. This test does it three times on
// one pipe. In each round it makes DONT_WAIT FULL receives of 4 bytes, one at a time, until one fails
// or 300 calls were made, and prints how many returned 0, the first failure's result, how many of
// the sends that serve them returned 0, the result of the wait for the pipe's event and whether
// every pending receive got its 4 bytes. Each call has its own buffer, size and timeout variable with
// static storage, since a pending call may write them after it returned. A DONT_WAIT receive never
// writes its size, so each buffer is prefilled with a marker and polled for at most 5 s. This test is
// alone and last of its kind, since many pending calls may strain a console.
//
// On a PS Vita TV on firmware 3.65 the first round returns 0 for 255 receives and fails the 256th
// with 0x80028225. The failed call is not given back, so it keeps one slot for good, and the second
// round returns 0 for 254 receives and the third for 253. All of them are served in each round.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAX_CALLS 300
#define ROUNDS 3
// The timeout each DONT_WAIT receive is given
#define RECEIVE_TIMEOUT_US 3000000

static SceUID pipe;
static volatile char bufs[MAX_CALLS][4];
static SceSize sizes[MAX_CALLS];
static SceUInt32 timeouts[MAX_CALLS];

// Returns how many of the first n buffers hold the piece the sends gave
static int count_filled(const char *piece, int n) {
    int count = 0;
    for (int i = 0; i < n; i++) {
        if (bufs[i][0] == piece[0] && bufs[i][1] == piece[1] && bufs[i][2] == piece[2] && bufs[i][3] == piece[3])
            count++;
    }
    return count;
}

int main(void) {
    static const char piece[4] = { 'a', 'b', 'c', 'd' };

    pipe = sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, 0x1000, NULL);

    for (int round = 1; round <= ROUNDS; round++) {
        // The calls before a failure all returned 0, so bufs[0] to bufs[zeros - 1] are pending
        int calls = 0, zeros = 0, first_failure = 0;
        while (calls < MAX_CALLS) {
            sizes[calls] = 0xDEAD;
            for (int i = 0; i < 4; i++)
                bufs[calls][i] = 'x';
            timeouts[calls] = RECEIVE_TIMEOUT_US;
            const int result = sceKernelReceiveMsgPipe(pipe, (void *)bufs[calls], sizeof(bufs[calls]), MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, &sizes[calls], &timeouts[calls]);
            calls++;
            if (result != 0) {
                first_failure = result;
                break;
            }
            zeros++;
        }
        PRINTF(zeros, "round %d: receives that returned 0", round);
        PRINTF(first_failure, "round %d: the first failure's result, 0 if none", round);

        int served = 0;
        for (int i = 0; i < zeros; i++) {
            SceSize size = 0xDEAD;
            SceUInt32 timeout = TEST_WAIT_US;
            if (sceKernelSendMsgPipe(pipe, (void *)piece, sizeof(piece), MSG_PIPE_MODE_FULL, &size, &timeout) == 0)
                served++;
        }
        PRINTF(served, "round %d: blocking sends that returned 0", round);

        SceUInt32 pattern = 0xDEAD;
        SceUInt64 user_data = 0;
        SceUInt32 event_timeout = 100000;
        PRINTF(sceKernelWaitEvent(pipe, EVENT_OUT, &pattern, &user_data, &event_timeout), "round %d: wait for the event", round);

        TEST_WAIT_FOR(count_filled(piece, zeros) == zeros);
        PRINTF(count_filled(piece, zeros) == zeros, "round %d: every pending receive got its 4 bytes", round);
    }

    sceKernelDeleteMsgPipe(pipe);
    test_exit();
    return 0;
}
