// DONT_WAIT message pipe calls whose pieces all have size 0 and a base that isn't NULL, and whether
// they post any event. The cases are a send and a receive, each with 1 piece and with 3 pieces. Every
// case uses a fresh pipe and keeps all 8 background workers busy with 8 DONT_WAIT FULL receives on a
// blocker pipe, so the calls wait in the queue. The call with empty pieces is queued first. A DONT_WAIT
// FULL send of 4 bytes to a separate sentinel pipe is queued behind it, and the test frees exactly one
// worker by sending 4 bytes to the blocker pipe, so the one free worker runs the two in order. When
// the sentinel's IN event shows, the empty call is over. The test then prints the pipe's event
// pattern and a poll of its IN, OUT and error bits, which would show an event the empty call posted.
// Last, it queues a real DONT_WAIT FULL send of 4 bytes to the pipe, waits for its IN event and prints
// the pattern and the poll again, which show that the pipe works and what the user data of the last
// event is. No UID is printed. Every wait has a timeout of 2 seconds.
//
// On a PS Vita TV on firmware 3.65 every empty call returns 0, for the send and the receive and
// with 1 or 3 pieces, and it posts no event. After the empty call the pattern is 0x4 and the poll
// returns 0x80028202. After the real send the pattern is 0x10005 and the poll returns 0 with the IN
// bit 0x1. The user data of that event has the size 4 in its high half and 0 in its low half.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define WORKERS 8
#define CAPACITY 0x1000
#define NOT_SET 0xDEAD
#define POLL_BITS (EVENT_IN | EVENT_OUT | 0x10)

static char blocker_bufs[WORKERS][4];
static char piece_bufs[3][4];
static char real_data[4] = { 'w', 'x', 'y', 'z' };
static char sentinel_data[4] = { 's', 'e', 'n', 't' };
static char release_data[4] = { 'f', 'r', 'e', 'e' };

static int waiting_receivers(SceUID pipe) {
    SceKernelMppInfo info = { .size = sizeof(info) };
    if (sceKernelGetMsgPipeInfo(pipe, &info) < 0)
        return -1;
    return info.numReceiveWaitThreads;
}

static SceUInt32 pattern_of(SceUID pipe) {
    SceUInt32 pattern = NOT_SET;
    const int result = sceKernelGetEventPattern(pipe, &pattern);
    return result < 0 ? (SceUInt32)result : pattern;
}

// Prints the pattern and a poll for the IN, OUT and error bits, with the user data if one is found
static void print_state(const char *name, const char *when, SceUID pipe) {
    PRINTF(pattern_of(pipe), "%s: the pattern %s", name, when);
    SceUInt32 bits = NOT_SET;
    SceUInt64 user_data = 0;
    const int result = sceKernelPollEvent(pipe, POLL_BITS, &bits, &user_data);
    PRINTF(result, "%s: poll for IN, OUT and error %s", name, when);
    if (result == 0) {
        PRINTF(bits, "%s: the bits it got %s", name, when);
        PRINTF((int)(user_data & 0xFFFFFFFF), "%s: the low half of the user data %s", name, when);
        PRINTF((int)(user_data >> 32), "%s: the high half of the user data %s", name, when);
    }
}

static void run_case(const char *name, int send, int count) {
    const SceUID pipe = sceKernelCreateMsgPipe("EmptyPieces", MSG_PIPE_TYPE_USER, 0, CAPACITY, NULL);
    const SceUID sentinel = sceKernelCreateMsgPipe("EmptyPieces sentinel", MSG_PIPE_TYPE_USER, 0, CAPACITY, NULL);
    const SceUID blocker = sceKernelCreateMsgPipe("EmptyPieces blocker", MSG_PIPE_TYPE_USER, 0, CAPACITY, NULL);
    for (int i = 0; i < WORKERS; i++)
        sceKernelReceiveMsgPipe(blocker, blocker_bufs[i], sizeof(blocker_bufs[i]), MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, NULL, NULL);
    TEST_WAIT_FOR(waiting_receivers(blocker) == WORKERS);
    PRINTF(waiting_receivers(blocker), "%s: receivers waiting on the blocker pipe", name);

    MsgPipeVector vectors[3];
    for (int i = 0; i < 3; i++) {
        vectors[i].base = piece_bufs[i];
        vectors[i].size = 0;
    }
    if (send)
        PRINTF(sceKernelSendMsgPipeVector(pipe, vectors, count, MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, NULL, NULL), "%s: DONT_WAIT call with empty pieces", name);
    else
        PRINTF(sceKernelReceiveMsgPipeVector(pipe, vectors, count, MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, NULL, NULL), "%s: DONT_WAIT call with empty pieces", name);
    PRINTF(sceKernelSendMsgPipe(sentinel, sentinel_data, sizeof(sentinel_data), MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, NULL, NULL), "%s: DONT_WAIT FULL send of 4 to the sentinel pipe", name);
    PRINTF(sceKernelTrySendMsgPipe(blocker, release_data, sizeof(release_data), MSG_PIPE_MODE_FULL, NULL), "%s: free one worker", name);
    SceUInt32 bits = NOT_SET, timeout = TEST_WAIT_US;
    SceUInt64 user_data;
    PRINTF(sceKernelWaitEvent(sentinel, EVENT_IN, &bits, &user_data, &timeout), "%s: wait for the sentinel's event", name);
    print_state(name, "after the empty call", pipe);

    PRINTF(sceKernelSendMsgPipe(pipe, real_data, sizeof(real_data), MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, NULL, NULL), "%s: DONT_WAIT FULL send of 4", name);
    bits = NOT_SET;
    timeout = TEST_WAIT_US;
    PRINTF(sceKernelWaitEvent(pipe, EVENT_IN, &bits, &user_data, &timeout), "%s: wait for the real send's event", name);
    print_state(name, "after the real send", pipe);

    int senders = NOT_SET, receivers = NOT_SET;
    sceKernelCancelMsgPipe(blocker, &senders, &receivers);
    TEST_WAIT_FOR(waiting_receivers(blocker) == 0);
    sceKernelDeleteMsgPipe(blocker);
    sceKernelDeleteMsgPipe(sentinel);
    sceKernelDeleteMsgPipe(pipe);
}

int main(void) {
    run_case("send, 1 piece", 1, 1);
    run_case("send, 3 pieces", 1, 3);
    run_case("receive, 1 piece", 0, 1);
    run_case("receive, 3 pieces", 0, 3);

    test_exit();
    return 0;
}
