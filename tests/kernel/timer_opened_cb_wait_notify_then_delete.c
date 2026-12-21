// Waits with callbacks through an opened UID of a timer, with a callback of the waiter thread
// notified, and the timer's creating UID deleted after the callback ran. The timer is never
// started, so its timer bit never comes. Each case has its own timer, with a name of its own, its
// own waiter thread and its own callback, and the cases run one after the other. The waiter creates
// its callback, counts its runs in the callback, waits with a timeout of 2 s, and deletes the
// callback before it returns. The cases:
// - notify first: the callback is notified and runs, and the waiter waits again, then the creating
//   UID is deleted and the opened UID is closed after the waiter ended
// - notify only: the creating UID is not deleted, and the callback is notified alone
// The main thread prints each step it takes, whether the waiter is still in its wait before the
// notify and before the delete, and the values the waiter left behind once it has ended.
//
// It has no case that deletes the creating UID before the notify: on a PS Vita TV on firmware 3.65
// that order, with sceKernelWaitEventCB or sceKernelWaitMultipleEventsCB, crashes the system.
//
// On a PS Vita TV on firmware 3.65 the callback runs once in both cases. The wait goes on after it,
// also once the creating UID is deleted, and ends with 0x80028005 (WAIT_TIMEOUT) and no bits. The
// close of the opened UID after the delete gives 0x80028241 (UNKNOWN_TIMER_ID).
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define NOT_DONE 0xDEAD

static SceUID creating, opened, callback, waiter_thread;
static volatile int callback_runs, waiter_ended;
static volatile int wait_result, got_bits;

// Counts each run of the callback
static int counting_callback(int notify_id, int count, int arg, void *common) {
    (void)notify_id;
    (void)count;
    (void)arg;
    (void)common;
    callback_runs++;
    return 0;
}

// Creates its callback, waits for the timer bit through the opened UID, then deletes the callback
static int waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    callback = sceKernelCreateCallback("waiter callback", 0, counting_callback, NULL);
    SceUInt32 timeout = TEST_WAIT_US;
    SceUInt32 bits = NOT_DONE;
    SceUInt64 user_data = 0;
    wait_result = sceKernelWaitEventCB(opened, EVENT_TIMER, &bits, &user_data, &timeout);
    got_bits = (int)bits;
    sceKernelDeleteCallback(callback);
    waiter_ended = 1;
    return 0;
}

// Returns whether thread is in any wait, or 0 when its info call fails
static int in_any_wait(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    return sceKernelGetThreadInfo(thread, &info) == 0 && info.waitType != 0;
}

// Creates the openable timer and opens it, then starts the waiter and waits until it is in its wait
static void start_case(const char *prefix, const char *name) {
    callback_runs = 0;
    waiter_ended = 0;
    wait_result = got_bits = NOT_DONE;
    creating = sceKernelCreateTimer(name, SCE_KERNEL_ATTR_OPENABLE, NULL);
    opened = sceKernelOpenTimer(name);
    PRINTF(creating < 0 ? creating : opened < 0 ? opened : 0, "%s: create the timer and open it", prefix);
    waiter_thread = test_start_thread(waiter);
    TEST_WAIT_FOR(in_any_wait(waiter_thread) || waiter_ended);
    PRINTF(!waiter_ended && in_any_wait(waiter_thread), "%s: the waiter is in its wait", prefix);
}

// Case notify first: the callback is notified and runs, then the creating UID is deleted
static void run_notify_first(void) {
    start_case("notify first", "Callback wait notify first");
    PRINT("notify first: the notify", sceKernelNotifyCallback(callback, 1));
    TEST_WAIT_FOR((callback_runs > 0 && in_any_wait(waiter_thread)) || waiter_ended);
    PRINT("notify first: the waiter waits again", !waiter_ended && in_any_wait(waiter_thread));
    PRINT("notify first: the delete of the creating UID", sceKernelDeleteTimer(creating));
    test_join_thread(waiter_thread);
    PRINT("notify first: the callback runs", callback_runs);
    PRINT("notify first: the wait result", wait_result);
    PRINT("notify first: the bits it got", got_bits);
}

// Case notify only: the callback is notified and runs, and the creating UID is left alone
static void run_notify_only(void) {
    start_case("notify only", "Callback wait notify only");
    sceKernelNotifyCallback(callback, 1);
    TEST_WAIT_FOR(callback_runs > 0 || waiter_ended);
    test_join_thread(waiter_thread);
    PRINT("notify only: the callback runs", callback_runs);
    PRINT("notify only: the wait result", wait_result);
}

int main(void) {
    run_notify_first();
    PRINT("notify first: the close of the opened UID", sceKernelCloseTimer(opened));

    run_notify_only();
    sceKernelDeleteTimer(creating);
    sceKernelCloseTimer(opened);

    test_exit();
    return 0;
}
