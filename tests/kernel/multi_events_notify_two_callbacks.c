// A set with notification that ends a multiple wait, when the waiting thread T registered two
// callbacks C1 and C2 to the event. The set marks the first callback of T before it wakes T, and
// the walk over the registered callbacks then notes the others. Every callback must be notified
// once. Every thread runs on core 0, T at 0xB0 below the main thread at 0x60, so T only runs while
// the main thread blocks. The main thread reads the callbacks' notifications before it joins T, and
// prints after the joins. No notification arrives while T sleeps without ending its wait. Each case
// has a fresh event E and F, and T waits with callbacks on E (A) and F (A). The cases:
// - two callbacks: C1 and C2 are registered to E, and a notifying set of E with A ends the OR wait.
//   The test checks that each callback gets one notification, and the order they run in.
// - a third callback: the main thread registers its callback C3 to E between the registrations of
//   C1 and C2. C3 is notified once too, and the main thread runs it with sceKernelCheckCallback.
// - the set matches F: C1 and C2 are registered to E, and the notifying set is on F. E's callbacks
//   get no notification.
// - callbacks on both events: C1 is registered to E and C2 to F, and the notifying set is on F.
//   Only C2 is notified.
// - AND wait, last entry: C1 and C2 are registered to E, a plain set of F with A leaves the AND wait
//   waiting, and the notifying set of E with A ends it.
// For each case it prints the registrations, the notify call, the patterns, T's status and the
// callbacks' notifications right after the set, then T's call and results, and the runs of the
// callbacks with the notify ID, count and argument each got, and the order they ran in.
//
// On a PS Vita TV on firmware 3.65 the notifying set ends T's call with one entry, and every
// callback registered to E, C1, C2 and the main thread's C3, is notified once with count 1 and the
// set's argument. C1 runs before C2, both before T's call returns, and C3 runs at the main thread's
// check.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
#define MULTI_EVENTS_WAIT_ID ((SceUID)0x80000000)
#define CB_MULTI_WAIT_TYPE (WAIT_TYPE_MP_EVENTS | WAIT_TYPE_CB)

// The wait gets three times the test's wait limit, so a wait that stays queued still ends
#define WAIT_LIMIT (3 * TEST_WAIT_US)

#define NOTIFY_ARG 0x55
#define NOTIFY_USER_DATA 0x33
#define PLAIN_USER_DATA 0x22
#define NOT_RUN 0xDEAD

// What a case does
typedef struct Case {
    const char *name;
    // The event, 0 for E and 1 for F, that C1 and C2 are registered to
    int c1_event;
    int c2_event;
    // Whether the main thread registers C3 to E between the registrations of C1 and C2
    int third;
    // Whether a plain set of F with A comes before the notifying set
    int plain_f_first;
    // The wait mode of T
    SceUInt32 mode;
    // The event, 0 for E and 1 for F, that the notifying set is on
    int target;
} Case;

static SceUID events[2];

// What T waits for, what it gets back, and where it is
static WaitEvent t_list[2];
static ResultEvent t_results[2];
static SceUInt32 t_mode;
static volatile int t_call, t_returned, t_runs_at_return;
static volatile int t_step, t_register1, t_register2;
static int t_c1_event, t_c2_event, t_handshake;
static volatile SceUID c1, c2;

// What each callback saw, indexed by 1 for C1, 2 for C2 and 3 for C3
static volatile int runs[4], got_id[4], got_count[4], got_arg[4];
static volatile int order[4], order_len;

// Records a run of callback which with its arguments, and the place it ran in
static void record(int which, int notify_id, int count, int arg) {
    runs[which]++;
    got_id[which] = notify_id;
    got_count[which] = count;
    got_arg[which] = arg;
    if (order_len < 4)
        order[order_len++] = which;
}

// The callbacks, one per ID
static int run_c1(int notify_id, int count, int arg, void *common) {
    (void)common;
    record(1, notify_id, count, arg);
    return 0;
}

static int run_c2(int notify_id, int count, int arg, void *common) {
    (void)common;
    record(2, notify_id, count, arg);
    return 0;
}

static int run_c3(int notify_id, int count, int arg, void *common) {
    (void)common;
    record(3, notify_id, count, arg);
    return 0;
}

// Creates C1 and C2, registers them, then waits with callbacks on the list. With the handshake it
// registers C1, lets the main thread register C3, then registers C2.
static int waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    c1 = sceKernelCreateCallback("c1", 0, run_c1, NULL);
    c2 = sceKernelCreateCallback("c2", 0, run_c2, NULL);
    t_register1 = sceKernelRegisterCallbackToEvent(events[t_c1_event], c1);
    if (t_handshake) {
        t_step = 1;
        TEST_WAIT_FOR(t_step == 2);
    }
    t_register2 = sceKernelRegisterCallbackToEvent(events[t_c2_event], c2);
    SceUInt32 timeout = WAIT_LIMIT;
    t_call = sceKernelWaitMultipleEventsCB(t_list, 2, t_mode, t_results, &timeout);
    t_runs_at_return = runs[1] + runs[2];
    t_returned = 1;
    sceKernelDeleteCallback(c1);
    sceKernelDeleteCallback(c2);
    return 0;
}

// Returns 1 for E, 2 for F and 0 for anything else
static int which_event(int id) {
    if (id == events[0])
        return 1;
    if (id == events[1])
        return 2;
    return 0;
}

// Returns the pattern of the event, or 0xDEAD if it can't be read
static SceUInt32 pattern_of(SceUID event) {
    SceUInt32 pattern = 0xDEAD;
    if (sceKernelGetEventPattern(event, &pattern) < 0)
        return 0xDEAD;
    return pattern;
}

// Returns the status of the thread, or 0xDEAD if it can't be read
static int status_of(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    return sceKernelGetThreadInfo(thread, &info) == 0 ? (int)info.status : 0xDEAD;
}

// Clears what the callbacks and T record before a case
static void reset(void) {
    t_call = 0xDEAD;
    t_returned = 0;
    t_runs_at_return = 0xDEAD;
    t_step = 0;
    t_register1 = t_register2 = 0xDEAD;
    c1 = c2 = 0;
    sceClibMemset(t_results, 0xAA, sizeof(t_results));
    order_len = 0;
    for (int i = 0; i < 4; i++) {
        runs[i] = 0;
        got_id[i] = got_count[i] = got_arg[i] = NOT_RUN;
        order[i] = 0;
    }
}

// Prints what the callback which saw when it ran
static void print_callback(const char *name, int which) {
    PRINTF(runs[which], "%s: runs of C%d", name, which);
    PRINTF(which_event(got_id[which]), "%s: C%d's notify ID is for", name, which);
    PRINTF(got_count[which], "%s: C%d's count", name, which);
    PRINTF(got_arg[which], "%s: C%d's argument", name, which);
}

// Runs one case
static void run_case(const Case *c) {
    const char *name = c->name;
    events[0] = sceKernelCreateSimpleEvent("e", EVENT_ATTR_MANUAL_RESET | EVENT_ATTR_NOTIFY_CB_ALL, 0, NULL);
    events[1] = sceKernelCreateSimpleEvent("f", EVENT_ATTR_MANUAL_RESET | EVENT_ATTR_NOTIFY_CB_ALL, 0, NULL);
    reset();
    t_list[0] = (WaitEvent){ events[0], EVENT_BIT_A };
    t_list[1] = (WaitEvent){ events[1], EVENT_BIT_A };
    t_mode = c->mode;
    t_c1_event = c->c1_event;
    t_c2_event = c->c2_event;
    t_handshake = c->third;
    const SceUID thread = sceKernelCreateThread("t", waiter, WAITER_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(thread, 0, NULL);

    SceUID c3 = 0;
    int register3 = 0xDEAD;
    if (c->third) {
        TEST_WAIT_FOR(t_step == 1 || t_returned);
        c3 = sceKernelCreateCallback("c3", 0, run_c3, NULL);
        register3 = sceKernelRegisterCallbackToEvent(events[0], c3);
        t_step = 2;
    }
    TEST_WAIT_FOR(test_in_wait(thread, CB_MULTI_WAIT_TYPE, MULTI_EVENTS_WAIT_ID) || t_returned);

    int plain_set = 0xDEAD, still_waits = 0xDEAD;
    if (c->plain_f_first) {
        plain_set = sceKernelSetEvent(events[1], EVENT_BIT_A, PLAIN_USER_DATA);
        still_waits = test_in_wait(thread, CB_MULTI_WAIT_TYPE, MULTI_EVENTS_WAIT_ID);
    }
    const int notify = sceKernelSetEventWithNotifyCallback(events[c->target], EVENT_BIT_A, NOTIFY_USER_DATA, NOTIFY_ARG);
    const SceUInt32 pattern_e = pattern_of(events[0]);
    const SceUInt32 pattern_f = pattern_of(events[1]);
    const int status = status_of(thread);
    const int pending1 = sceKernelGetCallbackCount(c1);
    const int pending2 = sceKernelGetCallbackCount(c2);
    const int pending3 = c->third ? sceKernelGetCallbackCount(c3) : 0;
    test_join_thread(thread);
    int check_first = 0xDEAD, check_second = 0xDEAD;
    if (c->third) {
        check_first = sceKernelCheckCallback();
        check_second = sceKernelCheckCallback();
        sceKernelDeleteCallback(c3);
    }

    PRINTF(t_register1, "%s: the registration of C1", name);
    if (c->third)
        PRINTF(register3, "%s: the registration of C3", name);
    PRINTF(t_register2, "%s: the registration of C2", name);
    if (c->plain_f_first) {
        PRINTF(plain_set, "%s: the plain set of F", name);
        PRINTF(still_waits, "%s: T still waits after the plain set", name);
    }
    PRINTF(notify, "%s: the notify", name);
    PRINTF(pattern_e, "%s: E's pattern after the notify", name);
    PRINTF(pattern_f, "%s: F's pattern after the notify", name);
    PRINTF(status, "%s: T's status after the notify", name);
    PRINTF(pending1, "%s: C1's notifications after the notify", name);
    PRINTF(pending2, "%s: C2's notifications after the notify", name);
    if (c->third)
        PRINTF(pending3, "%s: C3's notifications after the notify", name);
    PRINTF(t_call, "%s: T's call", name);
    for (int i = 0; i < (c->mode == EVENT_WAIT_MODE_AND ? 2 : 1); i++) {
        PRINTF(which_event(t_results[i].eventId), "%s: entry %d is for", name, i);
        PRINTF(t_results[i].result, "%s: entry %d result", name, i);
        PRINTF(t_results[i].resultPattern, "%s: entry %d bits", name, i);
        PRINTF((int)t_results[i].userData, "%s: entry %d user data", name, i);
    }
    PRINTF(t_runs_at_return, "%s: runs of C1 and C2 when the call returned", name);
    if (c->third) {
        PRINTF(check_first, "%s: the first check callback", name);
        PRINTF(check_second, "%s: the second check callback", name);
    }
    print_callback(name, 1);
    print_callback(name, 2);
    if (c->third)
        print_callback(name, 3);
    PRINTF(order[0], "%s: the callback that ran first", name);
    PRINTF(order[1], "%s: the callback that ran second", name);
    PRINTF(order[2], "%s: the callback that ran third", name);
    sceKernelDeleteSimpleEvent(events[0]);
    sceKernelDeleteSimpleEvent(events[1]);
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);

    const Case cases[] = {
        { "two callbacks", 0, 0, 0, 0, EVENT_WAIT_MODE_OR, 0 },
        { "a third callback", 0, 0, 1, 0, EVENT_WAIT_MODE_OR, 0 },
        { "the set matches F", 0, 0, 0, 0, EVENT_WAIT_MODE_OR, 1 },
        { "callbacks on both events", 0, 1, 0, 0, EVENT_WAIT_MODE_OR, 1 },
        { "AND wait, last entry", 0, 0, 0, 1, EVENT_WAIT_MODE_AND, 0 },
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        run_case(&cases[i]);

    test_exit();
    return 0;
}
