// A multiple event wait inside a callback that runs from an outer wait with callbacks. A thread T
// waits in sceKernelWaitSemaCB on a semaphore at 0, and owns callback C. The main thread notifies C
// while T is in that outer wait. C calls sceKernelWaitMultipleEvents, without callbacks, with OR on
// E1 (A) and E2 (B and D) and a timeout, and records the call's result, entries and time left. T and the
// main thread run on core 0, T at 0xB0 and the main thread at 0x60, so T only runs when the main
// thread blocks. The main thread reads T's state with no blocking call in between, and prints after
// the joins. The main thread notifies C only while T sits in the outer wait, never during a multiple
// wait with callbacks. The cases:
// - set ends the inner wait: a set of E2 ends the inner wait, C returns, and T waits on the
//   semaphore again until a signal ends the outer wait. The thread info of T is read before the
//   notify, inside the inner wait and back in the outer wait.
// - timeout ends the inner wait: the inner wait times out, and the outer wait still ends with the
//   signal
// - second run: C runs a second time from the same outer wait, with E1 set and E2 still set from
//   the first run, so the inner wait ends at once with both entries
//
// On a PS Vita TV on firmware 3.65 T shows the outer wait, type 0x80000020 on the semaphore, before
// the notify, the multiple wait, type 0x20000 with the UID 0x80000000, while C waits in it, and the
// outer wait again once C is done. The set of E2 ends the inner call with 1, and the inner timeout
// ends it too, and either way the outer wait goes on until the signal.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
#define NOT_DONE 0xDEAD
#define LONG_US (3 * TEST_WAIT_US)
// The timeout of an inner wait that should end by timing out, far shorter than the test's limits
#define SHORT_US 300000
#define OUTER_TYPE (WAIT_TYPE_SEMA | WAIT_TYPE_CB)
#define MULTI_EVENTS_WAIT_ID ((SceUID)0x80000000)
#define NOTIFY_ARG 0x77

// What C records of one inner call
typedef struct Run {
    int result;
    ResultEvent results[2];
    SceUInt32 time_left;
    int count;
    int arg;
} Run;

// What the main thread reads of T and the objects at one moment
typedef struct Snapshot {
    int status;
    SceUInt32 wait_type;
    int wait_is_multi;
    int wait_is_sema;
    int sema_waiters;
    int e1_waiters;
    int e2_waiters;
    int callback_count;
} Snapshot;

static SceUID sema, e1, e2, cb, thread;
static Run runs[2];
static volatile int runs_done;
static volatile SceUInt32 inner_timeout_us;
static volatile int outer_result, outer_returned;

// Records the notify count and argument, runs the inner wait and records what it gave back
static int nested_callback(int notify_id, int count, int arg, void *common) {
    (void)notify_id;
    (void)common;
    Run *run = &runs[runs_done];
    WaitEvent events[2] = { { e1, EVENT_BIT_A }, { e2, EVENT_BIT_B | EVENT_BIT_D } };
    SceUInt32 timeout = inner_timeout_us;
    sceClibMemset(run->results, 0xAA, sizeof(run->results));
    run->count = count;
    run->arg = arg;
    run->result = sceKernelWaitMultipleEvents(events, 2, EVENT_WAIT_MODE_OR, run->results, &timeout);
    run->time_left = timeout;
    runs_done++;
    return 0;
}

// Makes C, then waits on the semaphore with callbacks until the main thread signals it
static int outer_thread(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    cb = sceKernelCreateCallback("nested", 0, nested_callback, NULL);
    SceUInt32 timeout = LONG_US;
    outer_result = sceKernelWaitSemaCB(sema, 1, &timeout);
    outer_returned = 1;
    sceKernelDeleteCallback(cb);
    return 0;
}

// Returns the number of threads waiting on the event, as its info reports them
static int event_waiters(SceUID event) {
    EventInfo info = { .size = sizeof(info), .numWaitThreads = NOT_DONE };
    sceKernelGetEventInfo(event, &info);
    return info.numWaitThreads;
}

// Returns the number of threads waiting on the semaphore
static int sema_waiters(void) {
    SceKernelSemaInfo info = { .size = sizeof(info), .numWaitThreads = NOT_DONE };
    sceKernelGetSemaInfo(sema, &info);
    return info.numWaitThreads;
}

// Returns the semaphore's count
static int sema_count(void) {
    SceKernelSemaInfo info = { .size = sizeof(info), .currentCount = NOT_DONE };
    sceKernelGetSemaInfo(sema, &info);
    return info.currentCount;
}

// Returns the pattern of the event
static SceUInt32 pattern_of(SceUID event) {
    SceUInt32 pattern = NOT_DONE;
    sceKernelGetEventPattern(event, &pattern);
    return pattern;
}

// Reads T's thread info and the waiting counts, with no call that can block
static Snapshot snapshot(void) {
    Snapshot s = { .status = NOT_DONE, .wait_type = NOT_DONE };
    SceKernelThreadInfo info = { .size = sizeof(info) };
    if (sceKernelGetThreadInfo(thread, &info) == 0) {
        s.status = info.status;
        s.wait_type = info.waitType;
        s.wait_is_multi = info.waitId == MULTI_EVENTS_WAIT_ID;
        s.wait_is_sema = info.waitId == sema;
    }
    s.sema_waiters = sema_waiters();
    s.e1_waiters = event_waiters(e1);
    s.e2_waiters = event_waiters(e2);
    s.callback_count = sceKernelGetCallbackCount(cb);
    return s;
}

// Prints a snapshot under the label
static void print_snapshot(const char *label, const Snapshot *s) {
    PRINTF(s->status, "%s: T's status", label);
    PRINTF(s->wait_type, "%s: T's wait type", label);
    PRINTF(s->wait_is_multi, "%s: T's wait UID is 0x80000000", label);
    PRINTF(s->wait_is_sema, "%s: T's wait UID is the semaphore", label);
    PRINTF(s->sema_waiters, "%s: the semaphore's waiting threads", label);
    PRINTF(s->e1_waiters, "%s: E1's waiting threads", label);
    PRINTF(s->e2_waiters, "%s: E2's waiting threads", label);
    PRINTF(s->callback_count, "%s: C's notify count", label);
}

// Returns 1 for E1, 2 for E2 and 0 for anything else
static int is_for(SceUID id) {
    if (id == e1)
        return 1;
    if (id == e2)
        return 2;
    return 0;
}

// Prints what C recorded of the run with the entries it should have
static void print_run(const char *label, const Run *run, int entries) {
    PRINTF(run->count, "%s: C's notify count argument", label);
    PRINTF(run->arg, "%s: C's argument", label);
    PRINTF(run->result, "%s: the inner call", label);
    PRINTF(run->time_left > 1000000, "%s: the time left is over 1 s", label);
    PRINTF(run->time_left == 0, "%s: the time left is 0", label);
    for (int i = 0; i < entries; i++) {
        PRINTF(is_for(run->results[i].eventId), "%s: entry %d is for", label, i);
        PRINTF(run->results[i].result, "%s: entry %d result", label, i);
        PRINTF(run->results[i].resultPattern, "%s: entry %d bits", label, i);
        PRINTF((int)run->results[i].userData, "%s: entry %d user data", label, i);
    }
}

// Makes the objects and starts T, which returns once T is in its outer wait
static void start_case(void) {
    sema = sceKernelCreateSema("outer", 0, 0, 2, NULL);
    e1 = sceKernelCreateSimpleEvent("e1", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    e2 = sceKernelCreateSimpleEvent("e2", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    runs_done = 0;
    outer_result = NOT_DONE;
    outer_returned = 0;
    thread = sceKernelCreateThread("T", outer_thread, WAITER_PRIORITY, 0x4000, 0,
                                   SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(thread, 0, NULL);
    TEST_WAIT_FOR(test_in_wait(thread, OUTER_TYPE, sema) || outer_returned);
}

// Notifies C with the inner timeout, and returns once T is in the inner wait or C is done
static int notify_c(SceUInt32 timeout_us) {
    const int done_before = runs_done;
    inner_timeout_us = timeout_us;
    const int notify = sceKernelNotifyCallback(cb, NOTIFY_ARG);
    TEST_WAIT_FOR(test_in_wait(thread, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID) ||
                  runs_done > done_before || outer_returned);
    return notify;
}

// Returns once C's inner call is done and T waits in the outer wait again
static void wait_for_outer(int run_count) {
    TEST_WAIT_FOR((runs_done >= run_count && test_in_wait(thread, OUTER_TYPE, sema)) || outer_returned);
}

// Signals the semaphore, joins T and deletes the objects of the case
static int end_case(void) {
    const int signal = sceKernelSignalSema(sema, 1);
    test_join_thread(thread);
    return signal;
}

// Deletes the semaphore and the two events of the case
static void delete_objects(void) {
    sceKernelDeleteSema(sema);
    sceKernelDeleteSimpleEvent(e1);
    sceKernelDeleteSimpleEvent(e2);
}

// A set of E2 ends the inner wait, and a signal ends the outer wait
static void set_ends_inner(void) {
    start_case();
    const Snapshot before = snapshot();
    const int notify = notify_c(LONG_US);
    const Snapshot inner = snapshot();
    const int set = sceKernelSetEvent(e2, EVENT_BIT_B, 0x22);
    wait_for_outer(1);
    const Snapshot after = snapshot();
    const SceUInt32 e2_pattern = pattern_of(e2);
    const int signal = end_case();
    const int count_left = sema_count();
    print_snapshot("set ends the inner wait, before the notify", &before);
    PRINT("set ends the inner wait: the notify", notify);
    print_snapshot("set ends the inner wait, in the inner wait", &inner);
    PRINT("set ends the inner wait: the set", set);
    print_snapshot("set ends the inner wait, back in the outer wait", &after);
    PRINT("set ends the inner wait: C ran once", runs_done);
    print_run("set ends the inner wait", &runs[0], 1);
    PRINT("set ends the inner wait: E2 keeps bit B", (e2_pattern & EVENT_BIT_B) != 0);
    PRINT("set ends the inner wait: the signal", signal);
    PRINT("set ends the inner wait: the outer wait", outer_result);
    PRINT("set ends the inner wait: the semaphore count at the end", count_left);
    delete_objects();
}

// The inner wait times out, and a signal still ends the outer wait
static void timeout_ends_inner(void) {
    start_case();
    const int notify = notify_c(SHORT_US);
    const Snapshot inner = snapshot();
    wait_for_outer(1);
    const Snapshot after = snapshot();
    const int signal = end_case();
    const int count_left = sema_count();
    PRINT("timeout ends the inner wait: the notify", notify);
    print_snapshot("timeout ends the inner wait, in the inner wait", &inner);
    print_snapshot("timeout ends the inner wait, back in the outer wait", &after);
    PRINT("timeout ends the inner wait: C ran once", runs_done);
    print_run("timeout ends the inner wait", &runs[0], 0);
    PRINT("timeout ends the inner wait: the signal", signal);
    PRINT("timeout ends the inner wait: the outer wait", outer_result);
    PRINT("timeout ends the inner wait: the semaphore count at the end", count_left);
    delete_objects();
}

// C runs again from the same outer wait, and its inner wait finds E1 and E2 set
static void second_run(void) {
    start_case();
    notify_c(LONG_US);
    sceKernelSetEvent(e2, EVENT_BIT_B, 0x22);
    wait_for_outer(1);
    const int set_e1 = sceKernelSetEvent(e1, EVENT_BIT_A, 0x33);
    const int notify = notify_c(LONG_US);
    wait_for_outer(2);
    const Snapshot after = snapshot();
    const int signal = end_case();
    const int count_left = sema_count();
    PRINT("second run: the first inner call", runs[0].result);
    PRINT("second run: the set of E1", set_e1);
    PRINT("second run: the second notify", notify);
    PRINT("second run: C ran twice", runs_done);
    print_run("second run", &runs[1], 2);
    print_snapshot("second run, back in the outer wait", &after);
    PRINT("second run: the signal", signal);
    PRINT("second run: the outer wait", outer_result);
    PRINT("second run: the semaphore count at the end", count_left);
    delete_objects();
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);

    set_ends_inner();
    timeout_ends_inner();
    second_run();

    test_exit();
    return 0;
}
