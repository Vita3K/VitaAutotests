// How a sceKernelWaitMultipleEventsCB call runs its callbacks, and how its deadline, its count and
// a notify with callbacks change that. Callback C counts its runs, and each case sets what it does
// on a run: sleep, notify itself once, or return a value. A thread T creates C and makes the call,
// and the main thread notifies E with callbacks while T waits. T runs at 0xB0 on core 0 and the
// main thread at 0x60 on core 0. Times are only printed as comparisons. Each case has fresh events,
// C and T. The cases:
// - deadline shared: 600 ms into a wait with a timeout of 1 s, a notify runs C, which sleeps
//   600 ms. The deadline is shared by every pass, so the call ends right after C, before 1.4 s.
// - deadline during the top callback: C sleeps 400 ms before a call with a timeout of 200 ms, so the
//   deadline passes during the callback that runs at the top of the call, and the call returns
//   right after the callback instead of 200 ms later
// - count 0: a call with a count of 0 runs the pending callback and returns without sleeping
// - set wake: C notifies itself on its first run, and a set of E wakes the call, which then runs
//   the callback that is pending at its end
// - two notifies: a notify with callbacks that doesn't end the wait runs C, and the wait goes on,
//   for a second notify too, until a set of F ends it
// - callback returns negative: a negative return from C deletes C but doesn't end the call, which
//   waits out its timeout of 300 ms
// - non CB notify: a notify with callbacks reaches a wait without callbacks, which doesn't run C,
//   and a check runs it last, since it may hang on a wrong implementation
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
#define LONG_US (3 * TEST_WAIT_US)
#define CB_WAIT_TYPE (WAIT_TYPE_MP_EVENTS | WAIT_TYPE_CB)
#define MULTI_EVENTS_WAIT_ID ((SceUID)0x80000000)
// A join outlasts every wait of the waiter, so a waiter that times out is still joined
#define JOIN_US (2 * LONG_US)
// The timeout of the call whose callback returns a negative value
#define NEGATIVE_TIMEOUT_US 300000

static SceUID e, f, cb;
static volatile int runs, notify_self, wait_type_in_cb;
static volatile SceUInt32 callback_delay, callback_return;
static volatile int call_result, notify_after;
static volatile SceUInt32 time_left;
static volatile SceUInt64 elapsed;
// When the callback last returned, and whether the call returned within 100 ms of that
static volatile SceUInt64 callback_end;
static volatile int returned_soon;
static volatile int runs_at_return, runs_after_check;
static ResultEvent results[2];

// Counts its run, records the wait type of the thread it runs on, and then does what its case sets
static int counting_callback(int notify_id, int count, int arg, void *common) {
    (void)notify_id;
    (void)count;
    (void)arg;
    (void)common;
    runs++;
    SceKernelThreadInfo info = { .size = sizeof(info) };
    sceKernelGetThreadInfo(sceKernelGetThreadId(), &info);
    wait_type_in_cb = info.waitType;
    if (callback_delay)
        sceKernelDelayThread(callback_delay);
    callback_end = sceKernelGetProcessTimeWide();
    if (notify_self && runs == 1)
        sceKernelNotifyCallback(cb, 1);
    return (int)callback_return;
}

static void reset(void) {
    runs = notify_self = wait_type_in_cb = 0;
    callback_delay = callback_return = 0;
    call_result = notify_after = runs_at_return = runs_after_check = 0;
    time_left = 0;
    elapsed = 0;
    callback_end = 0;
    returned_soon = 0;
    sceClibMemset(results, 0xAA, sizeof(results));
}

static SceUID start_waiter(SceKernelThreadEntry entry) {
    const SceUID thread = sceKernelCreateThread("waiter", entry, WAITER_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(thread, 0, NULL);
    return thread;
}

// Waits for the thread to end, with a timeout, and deletes it
static void join_and_delete(SceUID thread) {
    SceUInt timeout = JOIN_US;
    sceKernelWaitThreadEnd(thread, NULL, &timeout);
    sceKernelDeleteThread(thread);
}

// Waits with callbacks on E and F, and reads the time the call took
static int deadline_shared_waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    cb = sceKernelCreateCallback("deadline", 0, counting_callback, NULL);
    sceKernelRegisterCallbackToEvent(e, cb);
    WaitEvent list[2] = { { e, EVENT_BIT_A }, { f, EVENT_BIT_A } };
    SceUInt32 timeout = 1000000;
    const SceUInt64 start = sceKernelGetProcessTimeWide();
    call_result = sceKernelWaitMultipleEventsCB(list, 2, EVENT_WAIT_MODE_OR, results, &timeout);
    elapsed = sceKernelGetProcessTimeWide() - start;
    time_left = timeout;
    sceKernelDeleteCallback(cb);
    return 0;
}

static void run_deadline_shared(void) {
    reset();
    callback_delay = 600000;
    e = sceKernelCreateSimpleEvent("e", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    f = sceKernelCreateSimpleEvent("f", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    const SceUID thread = start_waiter(deadline_shared_waiter);
    TEST_WAIT_FOR(test_in_wait(thread, CB_WAIT_TYPE, MULTI_EVENTS_WAIT_ID));
    // 600 ms into the wait, so a shared deadline ends the call at about 1.2 s, after the callback,
    // and one restarted at the callback would end it at about 1.6 s
    sceKernelDelayThread(600000);
    const int notify = sceKernelSetEventWithNotifyCallback(e, EVENT_BIT_B, 0, 0x55);
    join_and_delete(thread);

    PRINTF(notify, "deadline shared: the notify");
    PRINTF(call_result, "deadline shared: the call");
    PRINTF(runs, "deadline shared: runs of the callback");
    PRINTF(elapsed < 1400000, "deadline shared: it returned before 1.4 s");
    PRINTF(time_left, "deadline shared: the time left");

    sceKernelDeleteSimpleEvent(e);
    sceKernelDeleteSimpleEvent(f);
}

// Notifies C before the call, so the 400 ms callback runs at the top of a call with a 200 ms timeout
static int top_deadline_waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    cb = sceKernelCreateCallback("top", 0, counting_callback, NULL);
    sceKernelNotifyCallback(cb, 1);
    WaitEvent list[1] = { { e, EVENT_BIT_A } };
    SceUInt32 timeout = 200000;
    call_result = sceKernelWaitMultipleEventsCB(list, 1, EVENT_WAIT_MODE_OR, results, &timeout);
    returned_soon = sceKernelGetProcessTimeWide() - callback_end < 100000;
    time_left = timeout;
    sceKernelDeleteCallback(cb);
    return 0;
}

static void run_top_deadline(void) {
    reset();
    callback_delay = 400000;
    e = sceKernelCreateSimpleEvent("e", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    const SceUID thread = start_waiter(top_deadline_waiter);
    join_and_delete(thread);

    PRINTF(call_result, "deadline during the top callback: the call");
    PRINTF(time_left, "deadline during the top callback: the time left");
    PRINTF(runs, "deadline during the top callback: runs of the callback");
    PRINTF(returned_soon, "deadline during the top callback: it returned right after the callback");

    sceKernelDeleteSimpleEvent(e);
}

// Calls with a count of 0 and a pending callback, which runs and returns at once
static int count0_waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    cb = sceKernelCreateCallback("count 0", 0, counting_callback, NULL);
    sceKernelNotifyCallback(cb, 1);
    WaitEvent list[1] = { { e, EVENT_BIT_A } };
    SceUInt32 timeout = 1000000;
    call_result = sceKernelWaitMultipleEventsCB(list, 0, EVENT_WAIT_MODE_OR, results, &timeout);
    runs_at_return = runs;
    time_left = timeout;
    sceKernelCheckCallback();
    runs_after_check = runs;
    sceKernelDeleteCallback(cb);
    return 0;
}

static void run_count0(void) {
    reset();
    e = sceKernelCreateSimpleEvent("e", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    const SceUID thread = start_waiter(count0_waiter);
    join_and_delete(thread);

    PRINTF(call_result, "count 0: the call");
    PRINTF(runs_at_return, "count 0: runs of the callback when it returned");
    PRINTF(time_left == 1000000, "count 0: the time left is the one passed");
    PRINTF(wait_type_in_cb, "count 0: the wait type inside the callback");
    PRINTF(runs_after_check, "count 0: runs after a check");

    sceKernelDeleteSimpleEvent(e);
}

// Notifies C, which notifies itself on its first run, then waits on E until a set wakes it
static int set_wake_waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    cb = sceKernelCreateCallback("wake", 0, counting_callback, NULL);
    sceKernelNotifyCallback(cb, 1);
    WaitEvent list[1] = { { e, EVENT_BIT_A } };
    SceUInt32 timeout = LONG_US;
    call_result = sceKernelWaitMultipleEventsCB(list, 1, EVENT_WAIT_MODE_OR, results, &timeout);
    runs_at_return = runs;
    sceKernelCheckCallback();
    runs_after_check = runs;
    sceKernelDeleteCallback(cb);
    return 0;
}

static void run_set_wake(void) {
    reset();
    notify_self = 1;
    e = sceKernelCreateSimpleEvent("e", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    const SceUID thread = start_waiter(set_wake_waiter);
    test_wait_until_waiting(thread);
    SceKernelThreadInfo info = { .size = sizeof(info) };
    sceKernelGetThreadInfo(thread, &info);
    // The pending callback doesn't run while T sleeps, only once the set ends the wait
    const int runs_before_set = runs;
    PRINTF(info.waitType, "set wake: the wait type");
    PRINTF(info.waitId == MULTI_EVENTS_WAIT_ID, "set wake: the wait UID is 0x80000000");
    PRINTF(runs_before_set, "set wake: runs of the callback before the set");
    sceKernelSetEvent(e, EVENT_BIT_A, 0x66);
    join_and_delete(thread);

    PRINTF(call_result, "set wake: the call");
    PRINTF(results[0].userData, "set wake: entry 0 user data");
    PRINTF(runs_at_return, "set wake: runs of the callback when it returned");
    PRINTF(runs_after_check, "set wake: runs after a check");

    sceKernelDeleteSimpleEvent(e);
}

// Waits with callbacks on E and F, and returns once F is set
static int two_notifies_waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    cb = sceKernelCreateCallback("notified", 0, counting_callback, NULL);
    sceKernelRegisterCallbackToEvent(e, cb);
    WaitEvent list[2] = { { e, EVENT_BIT_A }, { f, EVENT_BIT_A } };
    SceUInt32 timeout = LONG_US;
    call_result = sceKernelWaitMultipleEventsCB(list, 2, EVENT_WAIT_MODE_OR, results, &timeout);
    sceKernelDeleteCallback(cb);
    return 0;
}

static void run_two_notifies(void) {
    reset();
    e = sceKernelCreateSimpleEvent("e", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    f = sceKernelCreateSimpleEvent("f", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    const SceUID thread = start_waiter(two_notifies_waiter);
    TEST_WAIT_FOR(test_in_wait(thread, CB_WAIT_TYPE, MULTI_EVENTS_WAIT_ID));

    sceKernelSetEventWithNotifyCallback(e, EVENT_BIT_B, 0, 0x55);
    TEST_WAIT_FOR(runs >= 1 && test_in_wait(thread, CB_WAIT_TYPE, MULTI_EVENTS_WAIT_ID));
    PRINTF(test_in_wait(thread, CB_WAIT_TYPE, MULTI_EVENTS_WAIT_ID), "two notifies: first notify: T waits again");

    const int notify = sceKernelSetEventWithNotifyCallback(e, EVENT_BIT_B, 0, 0x55);
    TEST_WAIT_FOR(runs >= 2 && test_in_wait(thread, CB_WAIT_TYPE, MULTI_EVENTS_WAIT_ID));
    PRINTF(notify, "two notifies: second notify: the notify");
    PRINTF(test_in_wait(thread, CB_WAIT_TYPE, MULTI_EVENTS_WAIT_ID), "two notifies: T waits again");
    PRINTF(runs, "two notifies: runs of the callback");

    sceKernelSetEvent(f, EVENT_BIT_A, 0);
    join_and_delete(thread);

    PRINTF(call_result, "two notifies: T's call");
    PRINTF(results[0].eventId == f, "two notifies: entry 0 is for F");

    sceKernelDeleteSimpleEvent(e);
    sceKernelDeleteSimpleEvent(f);
}

// Set by negative_waiter when its call lasted about its whole timeout
static volatile int waited_out;

// Returns a negative value from its callback, which is pending before the call
static int negative_waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    cb = sceKernelCreateCallback("negative", 0, counting_callback, NULL);
    callback_return = 0x80000000;
    sceKernelNotifyCallback(cb, 1);
    WaitEvent list[1] = { { e, EVENT_BIT_A } };
    SceUInt32 timeout = NEGATIVE_TIMEOUT_US;
    const SceUInt64 start = sceKernelGetProcessTimeWide();
    call_result = sceKernelWaitMultipleEventsCB(list, 1, EVENT_WAIT_MODE_OR, results, &timeout);
    waited_out = sceKernelGetProcessTimeWide() - start >= NEGATIVE_TIMEOUT_US - 50000;
    // The negative return deleted the callback, so this notify has no callback to reach
    notify_after = sceKernelNotifyCallback(cb, 1);
    // Cleans up C in case the negative return did not delete it
    sceKernelDeleteCallback(cb);
    return 0;
}

static void run_negative(void) {
    reset();
    e = sceKernelCreateSimpleEvent("e", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    const SceUID thread = start_waiter(negative_waiter);
    join_and_delete(thread);

    PRINTF(call_result, "callback returns negative: the call");
    PRINTF(runs, "callback returns negative: runs of the callback");
    PRINTF(waited_out, "callback returns negative: the call waited out its timeout");
    PRINTF(notify_after, "callback returns negative: a notify of C after");

    sceKernelDeleteSimpleEvent(e);
}

// Waits without callbacks on E and F, so a notify with callbacks doesn't run C
static int non_cb_waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    cb = sceKernelCreateCallback("non cb", 0, counting_callback, NULL);
    sceKernelRegisterCallbackToEvent(e, cb);
    WaitEvent list[2] = { { e, EVENT_BIT_A }, { f, EVENT_BIT_A } };
    SceUInt32 timeout = LONG_US;
    call_result = sceKernelWaitMultipleEvents(list, 2, EVENT_WAIT_MODE_OR, results, &timeout);
    runs_at_return = runs;
    sceKernelCheckCallback();
    runs_after_check = runs;
    sceKernelDeleteCallback(cb);
    return 0;
}

static void run_non_cb(void) {
    reset();
    e = sceKernelCreateSimpleEvent("e", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    f = sceKernelCreateSimpleEvent("f", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    const SceUID thread = start_waiter(non_cb_waiter);
    TEST_WAIT_FOR(test_in_wait(thread, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID));

    const int notify = sceKernelSetEventWithNotifyCallback(e, EVENT_BIT_B, 0, 0x55);
    // Read before the prints, which delay and let T run
    const int still_waiting = test_in_wait(thread, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID);
    PRINTF(notify, "non CB: the notify");
    PRINTF(still_waiting, "non CB: T still waits after the notify");

    sceKernelSetEvent(f, EVENT_BIT_A, 0);
    join_and_delete(thread);

    PRINTF(call_result, "non CB: T's call");
    PRINTF(runs_at_return, "non CB: runs of the callback when it returned");
    PRINTF(runs_after_check, "non CB: runs after a check");

    sceKernelDeleteSimpleEvent(e);
    sceKernelDeleteSimpleEvent(f);
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);

    run_deadline_shared();
    run_top_deadline();
    run_count0();
    run_set_wake();
    run_two_notifies();
    run_negative();
    run_non_cb();

    test_exit();
    return 0;
}
