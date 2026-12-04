// The NULL timeout of the wait on several events, with and without callbacks, and the wait on an
// unknown UID with a NULL result array, for OR and for AND. The main thread runs at 0x60 on core 0,
// and the waiters at 0xB0 on core 0. Cases:
// - no timeout: a waiter waits on one event with a NULL timeout. It stays in the wait until the
//   event is set, then reports the entry for the event. The same again with callbacks.
// - unknown UID, no results: a list with an unknown UID and an unset event, and a NULL result array.
//   OR returns at once and leaves the timeout as it was. AND sleeps until the timeout ends it. Then
//   the event's waiters are printed.

#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
#define MULTI_EVENTS_WAIT_ID ((SceUID)0x80000000)

// Joins of the waiters give up after three times the test's wait limit
#define WAIT_LIMIT (3 * TEST_WAIT_US)

static SceUID event;
static ResultEvent results[2];
static volatile int wait_returned;
static volatile int wait_result;

// Waits on event with a NULL timeout and no callbacks
static int plain_waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    WaitEvent list[1] = { { event, EVENT_BIT_A } };
    wait_result = sceKernelWaitMultipleEvents(list, 1, EVENT_WAIT_MODE_OR, results, NULL);
    wait_returned = 1;
    return 0;
}

// Waits on event with a NULL timeout and callbacks
static int callback_waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    WaitEvent list[1] = { { event, EVENT_BIT_A } };
    wait_result = sceKernelWaitMultipleEventsCB(list, 1, EVENT_WAIT_MODE_OR, results, NULL);
    wait_returned = 1;
    return 0;
}

// Starts a waiter on a new event with a NULL timeout, sets the event, and prints what the wait did
static void null_timeout_case(const char *name, SceKernelThreadEntry entry, SceUInt32 wait_type) {
    event = sceKernelCreateSimpleEvent("e", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    sceClibMemset(results, 0xAA, sizeof(results));
    wait_returned = 0;
    wait_result = 0xDEAD;

    const SceUID thread = sceKernelCreateThread("null", entry, WAITER_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(thread, 0, NULL);
    test_wait_until_waiting(thread);
    PRINTF(test_in_wait(thread, wait_type, MULTI_EVENTS_WAIT_ID), "%s: W waits", name);

    sceKernelSetEvent(event, EVENT_BIT_A, 0x11);
    // Deletes the event when the wait didn't end, so a wait that never ends still ends
    TEST_WAIT_FOR(wait_returned);
    int event_alive = 1;
    if (!wait_returned) {
        sceKernelDeleteSimpleEvent(event);
        event_alive = 0;
    }
    SceUInt32 timeout = WAIT_LIMIT;
    sceKernelWaitThreadEnd(thread, NULL, &timeout);
    sceKernelDeleteThread(thread);

    PRINTF(wait_result, "%s: the call", name);
    PRINTF(results[0].eventId == event, "%s: entry 0 is for E", name);
    PRINTF(results[0].result, "%s: entry 0 result", name);
    PRINTF(results[0].resultPattern, "%s: entry 0 bits", name);
    PRINTF((int)results[0].userData, "%s: entry 0 user data", name);

    if (event_alive)
        sceKernelDeleteSimpleEvent(event);
}

// Waits on an unknown UID and an unset event with a NULL result array, for OR and for AND
static void unknown_uid_case(void) {
    const SceUID unset = sceKernelCreateSimpleEvent("b", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    WaitEvent list[2] = { { 0x12345, EVENT_BIT_A }, { unset, EVENT_BIT_A } };

    SceUInt32 timeout = 1000000;
    const int or_result = sceKernelWaitMultipleEvents(list, 2, EVENT_WAIT_MODE_OR, NULL, &timeout);
    PRINTF(or_result, "OR, an unknown UID and unset B, no results: the call");
    PRINTF(timeout == 1000000, "OR, an unknown UID and unset B, no results: the timeout after it is the one passed");

    timeout = 1000;
    const int and_result = sceKernelWaitMultipleEvents(list, 2, EVENT_WAIT_MODE_AND, NULL, &timeout);
    PRINTF(and_result, "AND, an unknown UID and unset B, no results: the call");
    PRINTF(timeout, "AND, an unknown UID and unset B, no results: the timeout after it");

    EventInfo info = { .size = sizeof(info), .numWaitThreads = 0xDEAD };
    sceKernelGetEventInfo(unset, &info);
    PRINTF(info.numWaitThreads, "AND, an unknown UID and unset B, no results: B's waiters after the call");

    sceKernelDeleteSimpleEvent(unset);
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);

    null_timeout_case("no timeout", plain_waiter, WAIT_TYPE_MP_EVENTS);
    null_timeout_case("no timeout with callbacks", callback_waiter, WAIT_TYPE_CB | WAIT_TYPE_MP_EVENTS);
    unknown_uid_case();

    test_exit();
    return 0;
}
