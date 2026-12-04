// Pulses and notifies on simple events that have multiple waits, and how a plain wait on the same
// event shares them. A pulse wakes the waits whose bits it matches, in queue order. An auto reset
// event is taken by the first wait it wakes, and the walk stops there. A pulse with notification
// also runs the callbacks registered to the event. Every thread runs on core 0, the waiters at 0xB0
// below the main thread at 0x60, so a waiter only runs while the main thread blocks. Each waiter
// starts only after the one before it waits, which fixes the queue order. Every wait ends by its own
// timeout or by the call that wakes it, so a wrong implementation can't hang the test. The cases:
// - pulse, node then plain: manual reset E1 and E2. A multiple wait T on E1 (A) or E2 (A) starts
//   first, then a plain wait P on E1 (A). A pulse of E1 with A wakes both.
// - plain then node: the same with P queued first.
// - auto reset, node then plain: the same on auto reset events. The pulse wakes T only, P still
//   waits, and a set of E1 with A then wakes P.
// - auto reset, plain then node: the pulse wakes P only, T still waits, and a set of E2 with A then
//   wakes T.
// - pulse notify completes: T waits with callbacks on E (A) or F (A), and a pulse of E with A and
//   notification ends the wait. The callback runs before the wait returns.
// - pulse notify other bit: T waits with callbacks on E (B) or F (A). The pulse of E with A runs the
//   callback, but the wait goes on until a set of F with A.
// - notify mask: a set and a pulse with notification refuse the bits 0x1, 0x800000 and 0x10000, and
//   an unknown UID. Then a set of E with A ends the wait, and the callback never ran.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
#define MULTI_EVENTS_WAIT_ID ((SceUID)0x80000000)
#define CB_MULTI_WAIT_TYPE (WAIT_TYPE_MP_EVENTS | WAIT_TYPE_CB)

// Each wait gets three times the test's wait limit, so a wait that stays queued still ends
#define WAIT_LIMIT (3 * TEST_WAIT_US)

#define PULSE_USER_DATA 0x22
#define SET_USER_DATA 0x33
#define SET_E2_USER_DATA 0x44
#define NOTIFY_USER_DATA 0x66
#define NOTIFY_ARG 0x44
#define SET_NOTIFY_USER_DATA 0x77

static SceUID e1, e2, e, f;

// The multiple wait T and what it gets back
static WaitEvent node_list[2];
static ResultEvent node_results[2];
static volatile int node_call, node_returned, node_runs_at_return;

// The plain wait P and what it gets back
static volatile int plain_call, plain_returned;
static SceUInt32 plain_pattern;
static SceUInt64 plain_user_data;

// The callback of T, and what it saw when it ran
static volatile SceUID cb;
static volatile int runs, saw_arg, saw_pattern;

// Returns the pattern of the event, or 0xDEAD if it can't be read
static SceUInt32 pattern_of(SceUID event) {
    SceUInt32 pattern = 0xDEAD;
    if (sceKernelGetEventPattern(event, &pattern) < 0)
        return 0xDEAD;
    return pattern;
}

// Counts its run, and keeps the argument and the pattern of E it sees
static int notify_callback(int notify_id, int count, int arg, void *common) {
    (void)notify_id;
    (void)count;
    (void)common;
    runs++;
    saw_arg = arg;
    saw_pattern = (int)pattern_of(e);
    return 0;
}

// Waits on the node list with OR, without callbacks
static int node_waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = WAIT_LIMIT;
    node_call = sceKernelWaitMultipleEvents(node_list, 2, EVENT_WAIT_MODE_OR, node_results, &timeout);
    node_returned = 1;
    return 0;
}

// Creates the callback of T and registers it to E, then waits with callbacks on the node list
static int notify_waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    cb = sceKernelCreateCallback("notify", 0, notify_callback, NULL);
    sceKernelRegisterCallbackToEvent(e, cb);
    SceUInt32 timeout = WAIT_LIMIT;
    node_call = sceKernelWaitMultipleEventsCB(node_list, 2, EVENT_WAIT_MODE_OR, node_results, &timeout);
    node_runs_at_return = runs;
    node_returned = 1;
    sceKernelDeleteCallback(cb);
    return 0;
}

// Waits for A on E1 without a multiple wait
static int plain_waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = WAIT_LIMIT;
    plain_call = sceKernelWaitEvent(e1, EVENT_BIT_A, &plain_pattern, &plain_user_data, &timeout);
    plain_returned = 1;
    return 0;
}

// Clears what the waiters record before a case starts them
static void reset_waiters(void) {
    node_call = 0xDEAD;
    node_returned = 0;
    node_runs_at_return = 0xDEAD;
    sceClibMemset(node_results, 0xAA, sizeof(node_results));
    plain_call = 0xDEAD;
    plain_returned = 0;
    plain_pattern = 0xDEAD;
    plain_user_data = 0xDEAD;
    cb = 0;
    runs = 0;
    saw_arg = 0xDEAD;
    saw_pattern = 0xDEAD;
}

// Returns the number of threads waiting on the event, as its info reports them
static SceUInt32 waiters_of(SceUID event) {
    EventInfo info = { .size = sizeof(info), .numWaitThreads = 0xDEAD };
    sceKernelGetEventInfo(event, &info);
    return info.numWaitThreads;
}

// Returns the info of the thread, with status and wait type 0xDEAD where it can't be read
static SceKernelThreadInfo info_of(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    if (sceKernelGetThreadInfo(thread, &info) != 0)
        info.status = info.waitType = 0xDEAD;
    return info;
}

// Returns whether the thread has ended, which T only does after its wait returned
static int ended(SceUID thread) {
    return info_of(thread).status == SCE_THREAD_DORMANT;
}

// Starts T on core 0, and returns once it is in a wait of the type or has returned
static SceUID start_node(SceKernelThreadEntry entry, SceUInt32 wait_type) {
    const SceUID thread = sceKernelCreateThread("node", entry, WAITER_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(thread, 0, NULL);
    TEST_WAIT_FOR(test_in_wait(thread, wait_type, MULTI_EVENTS_WAIT_ID) || node_returned);
    return thread;
}

// Starts P on core 0, and returns once it is in its wait on E1 or has returned
static SceUID start_plain(void) {
    const SceUID thread = sceKernelCreateThread("plain", plain_waiter, WAITER_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(thread, 0, NULL);
    TEST_WAIT_FOR(test_in_wait(thread, WAIT_TYPE_EVENT, e1) || plain_returned);
    return thread;
}

// Prints the first entry of T's results, and whether it is for the event given
static void print_entry(const char *name, SceUID event) {
    PRINTF(node_results[0].eventId == event, "%s: T's entry 0 is for the event", name);
    PRINTF(node_results[0].resultPattern, "%s: T's entry 0 bits", name);
    PRINTF((int)node_results[0].userData, "%s: T's entry 0 user data", name);
}

// A manual reset E1 pulsed while T and P both wait on it, with P queued first when plain_first is set
static void pulse_manual(const char *name, int plain_first) {
    e1 = sceKernelCreateSimpleEvent("e1", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    e2 = sceKernelCreateSimpleEvent("e2", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    reset_waiters();
    node_list[0] = (WaitEvent){ e1, EVENT_BIT_A };
    node_list[1] = (WaitEvent){ e2, EVENT_BIT_A };
    SceUID node, plain;
    if (plain_first) {
        plain = start_plain();
        node = start_node(node_waiter, WAIT_TYPE_MP_EVENTS);
    } else {
        node = start_node(node_waiter, WAIT_TYPE_MP_EVENTS);
        plain = start_plain();
    }
    const int pulse = sceKernelPulseEvent(e1, EVENT_BIT_A, PULSE_USER_DATA);
    const SceUInt32 pattern = pattern_of(e1);
    const SceUInt32 waiting = waiters_of(e1);
    test_join_thread(node);
    test_join_thread(plain);
    PRINTF(pulse, "%s: the pulse", name);
    PRINTF(pattern, "%s: E1's pattern after the pulse", name);
    PRINTF(waiting, "%s: E1's waiting threads after the pulse", name);
    PRINTF(node_call, "%s: T's call", name);
    print_entry(name, e1);
    PRINTF(plain_call, "%s: P's call", name);
    PRINTF(plain_pattern, "%s: P's bits", name);
    PRINTF((int)plain_user_data, "%s: P's user data", name);
    sceKernelDeleteSimpleEvent(e1);
    sceKernelDeleteSimpleEvent(e2);
}

// The same on auto reset events with T queued first, where the pulse wakes T and a set of E1 wakes P
static void pulse_auto_node_first(void) {
    const char *name = "auto reset, node then plain";
    e1 = sceKernelCreateSimpleEvent("e1", EVENT_ATTR_AUTO_RESET, 0, NULL);
    e2 = sceKernelCreateSimpleEvent("e2", EVENT_ATTR_AUTO_RESET, 0, NULL);
    reset_waiters();
    node_list[0] = (WaitEvent){ e1, EVENT_BIT_A };
    node_list[1] = (WaitEvent){ e2, EVENT_BIT_A };
    const SceUID node = start_node(node_waiter, WAIT_TYPE_MP_EVENTS);
    const SceUID plain = start_plain();
    sceKernelPulseEvent(e1, EVENT_BIT_A, PULSE_USER_DATA);
    const SceUInt32 pattern = pattern_of(e1);
    const SceUInt32 waiting = waiters_of(e1);
    const int plain_waits = test_in_wait(plain, WAIT_TYPE_EVENT, e1);
    test_join_thread(node);
    PRINTF(pattern, "%s: E1's pattern after the pulse", name);
    PRINTF(waiting, "%s: E1's waiting threads after the pulse", name);
    PRINTF(plain_waits, "%s: P still waits after the pulse", name);
    print_entry(name, e1);
    sceKernelSetEvent(e1, EVENT_BIT_A, SET_USER_DATA);
    test_join_thread(plain);
    PRINTF((int)plain_user_data, "%s: P's user data", name);
    PRINTF(pattern_of(e1), "%s: E1's pattern at the end", name);
    sceKernelDeleteSimpleEvent(e1);
    sceKernelDeleteSimpleEvent(e2);
}

// The same on auto reset events with P queued first, where the pulse wakes P and a set of E2 wakes T
static void pulse_auto_plain_first(void) {
    const char *name = "auto reset, plain then node";
    e1 = sceKernelCreateSimpleEvent("e1", EVENT_ATTR_AUTO_RESET, 0, NULL);
    e2 = sceKernelCreateSimpleEvent("e2", EVENT_ATTR_AUTO_RESET, 0, NULL);
    reset_waiters();
    node_list[0] = (WaitEvent){ e1, EVENT_BIT_A };
    node_list[1] = (WaitEvent){ e2, EVENT_BIT_A };
    const SceUID plain = start_plain();
    const SceUID node = start_node(node_waiter, WAIT_TYPE_MP_EVENTS);
    sceKernelPulseEvent(e1, EVENT_BIT_A, PULSE_USER_DATA);
    const int node_waits = test_in_wait(node, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID);
    test_join_thread(plain);
    sceKernelSetEvent(e2, EVENT_BIT_A, SET_E2_USER_DATA);
    test_join_thread(node);
    PRINTF(node_waits, "%s: T still waits after the pulse", name);
    PRINTF((int)plain_user_data, "%s: P's user data", name);
    print_entry(name, e2);
    sceKernelDeleteSimpleEvent(e1);
    sceKernelDeleteSimpleEvent(e2);
}

// A pulse of E with A and notification ends T's wait, and the callback runs before the wait returns
static void pulse_notify_completes(void) {
    const char *name = "pulse notify completes";
    e = sceKernelCreateSimpleEvent("e", EVENT_ATTR_MANUAL_RESET | EVENT_ATTR_NOTIFY_CB_ALL, 0, NULL);
    f = sceKernelCreateSimpleEvent("f", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    reset_waiters();
    node_list[0] = (WaitEvent){ e, EVENT_BIT_A };
    node_list[1] = (WaitEvent){ f, EVENT_BIT_A };
    const SceUID node = start_node(notify_waiter, CB_MULTI_WAIT_TYPE);
    sceKernelPulseEventWithNotifyCallback(e, EVENT_BIT_A, NOTIFY_USER_DATA, NOTIFY_ARG);
    const SceUInt32 pattern = pattern_of(e);
    const SceUInt32 waiting = waiters_of(e);
    const int notifications = sceKernelGetCallbackCount(cb);
    const SceKernelThreadInfo node_info = info_of(node);
    test_join_thread(node);
    PRINTF(pattern, "%s: E's pattern after the pulse", name);
    PRINTF(waiting, "%s: E's waiting threads after the pulse", name);
    PRINTF(notifications, "%s: the callback's notifications after the pulse", name);
    PRINTF((int)node_info.status, "%s: T's status after the pulse", name);
    PRINTF((int)node_info.waitType, "%s: T's wait type after the pulse", name);
    PRINTF(runs, "%s: runs of the callback", name);
    PRINTF(saw_arg, "%s: the callback's argument", name);
    PRINTF(saw_pattern, "%s: E's pattern in the callback", name);
    PRINTF(node_call, "%s: T's call", name);
    print_entry(name, e);
    PRINTF(node_runs_at_return, "%s: runs of the callback when the call returned", name);
    sceKernelDeleteSimpleEvent(e);
    sceKernelDeleteSimpleEvent(f);
}

// A pulse of E with A and notification runs the callback, and T's wait goes on until a set of F
static void pulse_notify_other_bit(void) {
    const char *name = "pulse notify other bit";
    e = sceKernelCreateSimpleEvent("e", EVENT_ATTR_MANUAL_RESET | EVENT_ATTR_NOTIFY_CB_ALL, 0, NULL);
    f = sceKernelCreateSimpleEvent("f", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    reset_waiters();
    node_list[0] = (WaitEvent){ e, EVENT_BIT_B };
    node_list[1] = (WaitEvent){ f, EVENT_BIT_A };
    const SceUID node = start_node(notify_waiter, CB_MULTI_WAIT_TYPE);
    sceKernelPulseEventWithNotifyCallback(e, EVENT_BIT_A, NOTIFY_USER_DATA, NOTIFY_ARG);
    const SceUInt32 waiting = waiters_of(e);
    const int notifications = sceKernelGetCallbackCount(cb);
    // Waits for the callback and for T to wait again, at most 2 seconds, or until T ended
    const SceUInt64 end = sceKernelGetProcessTimeWide() + 2000000;
    while (!(runs >= 1 && test_in_wait(node, CB_MULTI_WAIT_TYPE, MULTI_EVENTS_WAIT_ID)) && !ended(node) &&
           sceKernelGetProcessTimeWide() < end)
        sceKernelDelayThread(1000);
    const int waits_again = test_in_wait(node, CB_MULTI_WAIT_TYPE, MULTI_EVENTS_WAIT_ID);
    sceKernelSetEvent(f, EVENT_BIT_A, 0);
    test_join_thread(node);
    PRINTF(waiting, "%s: E's waiting threads after the pulse", name);
    PRINTF(notifications, "%s: the callback's notifications after the pulse", name);
    PRINTF(runs, "%s: runs of the callback", name);
    PRINTF(saw_pattern, "%s: E's pattern in the callback", name);
    PRINTF(waits_again, "%s: T waits again", name);
    PRINTF(node_call, "%s: T's call", name);
    print_entry(name, f);
    sceKernelDeleteSimpleEvent(e);
    sceKernelDeleteSimpleEvent(f);
}

// Set and pulse calls with notification that are refused, then a set that ends T's wait
static void notify_refused(void) {
    const char *name = "notify mask";
    e = sceKernelCreateSimpleEvent("e", EVENT_ATTR_MANUAL_RESET | EVENT_ATTR_NOTIFY_CB_ALL, 0, NULL);
    f = sceKernelCreateSimpleEvent("f", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    reset_waiters();
    node_list[0] = (WaitEvent){ e, EVENT_BIT_A };
    node_list[1] = (WaitEvent){ f, EVENT_BIT_A };
    const SceUID node = start_node(notify_waiter, CB_MULTI_WAIT_TYPE);
    const int set_bit_1 = sceKernelSetEventWithNotifyCallback(e, 0x1, 0, NOTIFY_ARG);
    const int set_bit_800000 = sceKernelSetEventWithNotifyCallback(e, 0x800000, 0, NOTIFY_ARG);
    const int pulse_bit_10000 = sceKernelPulseEventWithNotifyCallback(e, 0x10000, 0, NOTIFY_ARG);
    // A deleted event's UID is unknown to the kernel
    const SceUID gone = sceKernelCreateSimpleEvent("gone", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    sceKernelDeleteSimpleEvent(gone);
    const int set_gone = sceKernelSetEventWithNotifyCallback(gone, EVENT_BIT_A, 0, NOTIFY_ARG);
    const int pulse_gone = sceKernelPulseEventWithNotifyCallback(gone, EVENT_BIT_A, 0, NOTIFY_ARG);
    const int notifications = sceKernelGetCallbackCount(cb);
    const int still_waits = test_in_wait(node, CB_MULTI_WAIT_TYPE, MULTI_EVENTS_WAIT_ID);
    const SceUInt32 pattern = pattern_of(e);
    sceKernelSetEvent(e, EVENT_BIT_A, SET_NOTIFY_USER_DATA);
    test_join_thread(node);
    PRINTF(set_bit_1, "%s: the set with bit 0x1", name);
    PRINTF(set_bit_800000, "%s: the set with bit 0x800000", name);
    PRINTF(pulse_bit_10000, "%s: the pulse with bit 0x10000", name);
    PRINTF(set_gone, "%s: the set with an unknown UID", name);
    PRINTF(pulse_gone, "%s: the pulse with an unknown UID", name);
    PRINTF(notifications, "%s: the callback's notifications", name);
    PRINTF(still_waits, "%s: T still waits", name);
    PRINTF(pattern, "%s: E's pattern", name);
    PRINTF(node_call, "%s: T's call", name);
    print_entry(name, e);
    PRINTF(runs, "%s: runs of the callback", name);
    sceKernelDeleteSimpleEvent(e);
    sceKernelDeleteSimpleEvent(f);
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);

    pulse_manual("pulse, node then plain", 0);
    pulse_manual("plain then node", 1);
    pulse_auto_node_first();
    pulse_auto_plain_first();
    pulse_notify_completes();
    pulse_notify_other_bit();
    // Last, since it has the most checks
    notify_refused();

    test_exit();
    return 0;
}
