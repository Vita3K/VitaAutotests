// What a thread that waits for a pipe's error event sees when the pipe is deleted while a DONT_WAIT
// FULL receive of 4 bytes is pending on it. A thread waits with sceKernelWaitEvent for the error
// bit 0x10 on the pipe, with a 2 second timeout, then the pipe is deleted. The test records the
// waiter's result, its output bits and both halves of its user data, and prints them after the
// join.
// The cases:
// - running: the receive is accepted and the test checks with sceKernelGetMsgPipeInfo that one
//   receiver waits on the pipe before the delete.
// - queued: 8 DONT_WAIT FULL receives wait on a blocker pipe, so the receive on the pipe that gets
//   deleted is accepted but no receiver waits on that pipe yet. The delete comes before the blocker
//   pipe is cancelled, which ends the 8 blocker receives.
// Each case then makes 8 DONT_WAIT FULL receives on a fresh pipe and prints how many receivers wait
// on it. Only 8 receives wait at once, so all 8 waiting shows that the earlier receives left no
// stuck background work.
//
// On a PS Vita TV on firmware 3.65 the delete returns 0 and ends the event waiter with 0x80028006,
// the bits 0x10 and user data 0, the same as a delete with no pending receive. This holds in both
// cases, so a receive that was waiting when the pipe went and one that never started add no event
// of their own. In the queued case no receiver waits on the pipe before the delete, and the cancel
// of the blocker pipe ends 8 receivers. In both cases the 8 receives on the fresh pipe return 0 and
// 8 receivers wait on that pipe.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define NOT_DONE 0xDEAD
#define BLOCKERS 8

static SceUID target;
static volatile int w_returned;
static int w_result;
static SceUInt32 w_bits;
static SceUInt64 w_user_data;

static char bufs[BLOCKERS + 1][4];
// The buffers of the receives on the fresh pipe
static char fresh_bufs[BLOCKERS][4];

// Waits for the error bit on the target pipe
static int waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = TEST_WAIT_US;
    w_result = sceKernelWaitEvent(target, 0x10, &w_bits, &w_user_data, &timeout);
    w_returned = 1;
    return 0;
}

// Returns how many receivers wait on the pipe
static int receivers_of(SceUID pipe) {
    SceKernelMppInfo info = { .size = sizeof(info) };
    if (sceKernelGetMsgPipeInfo(pipe, &info) < 0)
        return -1;
    return info.numReceiveWaitThreads;
}

// Makes a DONT_WAIT FULL receive of 4 bytes into buf, and returns its result
static int queue_receive(SceUID pipe, char *buf) {
    return sceKernelReceiveMsgPipe(pipe, buf, 4, MSG_PIPE_MODE_FULL | MSG_PIPE_MODE_DONT_WAIT, NULL, NULL);
}

// Starts the waiter on the target pipe and returns once it waits for the pipe's event or returned
static SceUID start_waiter(void) {
    w_returned = 0;
    w_result = NOT_DONE;
    w_bits = 0xAAAAAAAA;
    w_user_data = 0xAAAAAAAAAAAAAAAAull;
    const SceUID thread = test_start_thread(waiter);
    TEST_WAIT_FOR(test_in_wait(thread, WAIT_TYPE_EVENT, target) || w_returned);
    return thread;
}

// Prints what the waiter got
static void print_waiter(const char *name) {
    PRINTF(w_result, "%s: the waiter's wait", name);
    PRINTF(w_bits, "%s: its output bits", name);
    PRINTF((int)w_user_data, "%s: its user data low half", name);
    PRINTF((int)(w_user_data >> 32), "%s: its user data high half", name);
}

// 8 receives on a fresh pipe, ended by a cancel. Prints how many receivers wait on the pipe.
static void print_fresh_receive(const char *name) {
    const SceUID fresh = sceKernelCreateMsgPipe("fresh", MSG_PIPE_TYPE_USER, 0, 0x100, NULL);
    int accepted = 0;
    for (int i = 0; i < BLOCKERS; i++) {
        if (queue_receive(fresh, fresh_bufs[i]) == 0)
            accepted++;
    }
    PRINTF(accepted, "%s: the receives on a fresh pipe that returned 0", name);
    TEST_WAIT_FOR(receivers_of(fresh) == BLOCKERS);
    PRINTF(receivers_of(fresh), "%s: the receivers waiting on the fresh pipe", name);
    int senders = NOT_DONE, receivers = NOT_DONE;
    sceKernelCancelMsgPipe(fresh, &senders, &receivers);
    sceKernelDeleteMsgPipe(fresh);
}

// The receive is waiting in the background when the pipe is deleted
static void running_case(void) {
    target = sceKernelCreateMsgPipe("target", MSG_PIPE_TYPE_USER, 0, 0x100, NULL);
    const int queued = queue_receive(target, bufs[BLOCKERS]);
    TEST_WAIT_FOR(receivers_of(target) == 1);
    const int before = receivers_of(target);
    const SceUID w = start_waiter();
    const int waits = test_in_wait(w, WAIT_TYPE_EVENT, target);
    const int deleted = sceKernelDeleteMsgPipe(target);
    test_join_thread(w);
    PRINTF(queued, "running: the receive's call");
    PRINTF(before, "running: the receivers waiting before the delete");
    PRINTF(waits, "running: the waiter waits before the delete");
    PRINTF(deleted, "running: the delete");
    print_waiter("running");
    print_fresh_receive("running");
}

// The receive is still queued when the pipe is deleted, since every background worker is busy
static void queued_case(void) {
    const SceUID blocker = sceKernelCreateMsgPipe("blocker", MSG_PIPE_TYPE_USER, 0, 0x100, NULL);
    int blockers_queued = 0;
    for (int i = 0; i < BLOCKERS; i++) {
        if (queue_receive(blocker, bufs[i]) == 0)
            blockers_queued++;
    }
    TEST_WAIT_FOR(receivers_of(blocker) == BLOCKERS);
    const int blocked = receivers_of(blocker);
    target = sceKernelCreateMsgPipe("target", MSG_PIPE_TYPE_USER, 0, 0x100, NULL);
    const int queued = queue_receive(target, bufs[BLOCKERS]);
    const SceUID w = start_waiter();
    const int waits = test_in_wait(w, WAIT_TYPE_EVENT, target);
    const int target_receivers = receivers_of(target);
    const int deleted = sceKernelDeleteMsgPipe(target);
    test_join_thread(w);
    int senders = NOT_DONE, receivers = NOT_DONE;
    const int cancelled = sceKernelCancelMsgPipe(blocker, &senders, &receivers);
    PRINTF(blockers_queued, "queued: the blocker receives that returned 0");
    PRINTF(blocked, "queued: the receivers waiting on the blocker pipe");
    PRINTF(queued, "queued: the receive's call");
    PRINTF(target_receivers, "queued: the receivers waiting on the pipe before the delete");
    PRINTF(waits, "queued: the waiter waits before the delete");
    PRINTF(deleted, "queued: the delete");
    print_waiter("queued");
    PRINTF(cancelled, "queued: the cancel of the blocker pipe");
    PRINTF(senders, "queued: the senders it ended");
    PRINTF(receivers, "queued: the receivers it ended");
    print_fresh_receive("queued");
    sceKernelDeleteMsgPipe(blocker);
}

int main(void) {
    running_case();
    queued_case();
    test_exit();
    return 0;
}
