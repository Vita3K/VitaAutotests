// How a set or a pulse walks the multiple waits of an event, and how an auto reset consume and a
// timed out AND wait treat the events they list. Every thread runs on core 0, the waiters at 0xB0
// below the main thread at 0x60, so a waiter that a set woke can't run before the main thread
// blocks. The main thread reads what it needs before it joins a waiter, and prints after the
// joins. The cases:
// - no match: a set of e1 with B and a pulse of e1 with C pass the wait on e1 (A) by. The wait
//   stays, and e1 keeps the B bit. A set of e2 with B ends the wait with one entry for e2.
// - scan consume: a wait on an auto reset e1 with A and D set takes A only. D stays in e1.
// - set consume: a set of an auto reset e1 with A and D ends a wait on e1 (A). The entry records
//   A only, and D stays in e1.
// - delete then timeout: an AND wait on e1 and e2 is still there after e1 is deleted. It then times
//   out, and its entry for e1 has the delete result and the delete bit.
// - counts after one wait: two waits list e1 and e2, and one of them ends. Each event then counts
//   only the nodes of the waits still there.
// - pattern bits: a set, a pulse and a cancel with the bit 0x10000 are refused. Then 0x20000,
//   0x80000 and 0x800000 are set in turn, each followed by a clear.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
#define MULTI_EVENTS_WAIT_ID ((SceUID)0x80000000)

// Each wait gets three times the test's wait limit, so a wait that stays queued still ends
#define WAIT_LIMIT (3 * TEST_WAIT_US)

// The timeout of the wait that times out, and of the main thread's own scan wait
#define SHORT_TIMEOUT 1000000

// The user data of the cancel that writes a count
#define CANCEL_USER_DATA 0x55

// What one waiter thread waits for, and what it gets back
typedef struct Job {
    WaitEvent events[2];
    SceUInt32 mode;
    SceUInt32 timeout;
    ResultEvent results[2];
    int result;
    volatile int returned;
} Job;

static Job jobs[2];
static SceUID e1, e2;

// Waits on the events of the job at the index it was started with
static int waiter(SceSize args, void *argp) {
    (void)args;
    Job *job = &jobs[*(int *)argp];
    SceUInt32 timeout = job->timeout;
    job->result = sceKernelWaitMultipleEvents(job->events, 2, job->mode, job->results, &timeout);
    job->returned = 1;
    return 0;
}

// Sets the mode and timeout of a job, and clears its results
static void set_job(int index, SceUInt32 mode, SceUInt32 timeout) {
    jobs[index].mode = mode;
    jobs[index].timeout = timeout;
    jobs[index].result = 0xDEAD;
    jobs[index].returned = 0;
    sceClibMemset(jobs[index].results, 0xAA, sizeof(jobs[index].results));
}

// Starts the waiter of the job on core 0, and returns once it is in its wait or has returned
static SceUID start_waiter(int index) {
    const SceUID thread = sceKernelCreateThread("waiter", waiter, WAITER_PRIORITY, 0x4000, 0,
                                                SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(thread, sizeof(index), &index);
    TEST_WAIT_FOR(test_in_wait(thread, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID) ||
                  jobs[index].returned);
    return thread;
}

// Waits for a waiter to end, then deletes it. The waiter's own timeout bounds the join.
static void join_waiter(SceUID thread) {
    test_join_thread(thread);
}

// Returns whether thread is still in a multiple wait
static int still_waiting(SceUID thread) {
    return test_in_wait(thread, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID);
}

// Returns the pattern of the event, or 0xDEAD if it can't be read
static SceUInt32 pattern_of(SceUID event) {
    SceUInt32 pattern = 0xDEAD;
    if (sceKernelGetEventPattern(event, &pattern) < 0)
        return 0xDEAD;
    return pattern;
}

// Returns the number of threads waiting on the event, as its info reports them
static SceUInt32 waiters_of(SceUID event) {
    EventInfo info = { .size = sizeof(info), .numWaitThreads = 0xDEAD };
    sceKernelGetEventInfo(event, &info);
    return info.numWaitThreads;
}

// Creates e1 and e2 as manual reset events with no bits
static void create_manual_events(void) {
    e1 = sceKernelCreateSimpleEvent("e1", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    e2 = sceKernelCreateSimpleEvent("e2", EVENT_ATTR_MANUAL_RESET, 0, NULL);
}

// Deletes e1 and e2
static void delete_events(void) {
    sceKernelDeleteSimpleEvent(e1);
    sceKernelDeleteSimpleEvent(e2);
}

// A set of e1 with B and a pulse of e1 with C pass the wait on e1 (A) by, and e2 ends it
static void no_match(void) {
    create_manual_events();
    set_job(0, EVENT_WAIT_MODE_OR, WAIT_LIMIT);
    jobs[0].events[0] = (WaitEvent){ e1, EVENT_BIT_A };
    jobs[0].events[1] = (WaitEvent){ e2, EVENT_BIT_B };
    const SceUID thread = start_waiter(0);
    const int set_e1 = sceKernelSetEvent(e1, EVENT_BIT_B, 0x11);
    const int still_after_set = still_waiting(thread);
    const SceUInt32 waiters_after_set = waiters_of(e1);
    const int pulse_e1 = sceKernelPulseEvent(e1, EVENT_BIT_C, 0x12);
    const int still_after_pulse = still_waiting(thread);
    sceKernelSetEvent(e2, EVENT_BIT_B, 0x22);
    join_waiter(thread);
    PRINT("no match: the set of E with B", set_e1);
    PRINT("no match: T still waits", still_after_set);
    PRINT("no match: E's waiters", waiters_after_set);
    PRINT("no match: the pulse of E with C", pulse_e1);
    PRINT("no match: T still waits after the pulse", still_after_pulse);
    PRINT("no match: the call", jobs[0].result);
    PRINT("no match: entry 0 is for F", jobs[0].results[0].eventId == e2);
    PRINT("no match: entry 0 bits", jobs[0].results[0].resultPattern);
    PRINT("no match: entry 0 user data", (int)jobs[0].results[0].userData);
    PRINT("no match: E's pattern after", pattern_of(e1));
    delete_events();
}

// A wait on an auto reset e1 with A and D set takes A only, and D stays
static void scan_consume(void) {
    e1 = sceKernelCreateSimpleEvent("e1", EVENT_ATTR_AUTO_RESET, EVENT_BIT_A | EVENT_BIT_D, NULL);
    WaitEvent scan_list[1] = { { e1, EVENT_BIT_A } };
    ResultEvent scan_results[2];
    sceClibMemset(scan_results, 0xAA, sizeof(scan_results));
    SceUInt32 timeout = SHORT_TIMEOUT;
    const int call = sceKernelWaitMultipleEvents(scan_list, 1, EVENT_WAIT_MODE_OR, scan_results, &timeout);
    PRINT("scan consume: the call", call);
    PRINT("scan consume: entry 0 bits", scan_results[0].resultPattern);
    PRINT("scan consume: E's pattern after", pattern_of(e1));
    sceKernelDeleteSimpleEvent(e1);
}

// A set of an auto reset e1 with A and D ends a wait on e1 (A), records A only, and D stays
static void set_consume(void) {
    e1 = sceKernelCreateSimpleEvent("e1", EVENT_ATTR_AUTO_RESET, 0, NULL);
    e2 = sceKernelCreateSimpleEvent("e2", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    set_job(0, EVENT_WAIT_MODE_OR, WAIT_LIMIT);
    jobs[0].events[0] = (WaitEvent){ e1, EVENT_BIT_A };
    jobs[0].events[1] = (WaitEvent){ e2, EVENT_BIT_A };
    const SceUID thread = start_waiter(0);
    sceKernelSetEvent(e1, EVENT_BIT_A | EVENT_BIT_D, 0x33);
    join_waiter(thread);
    PRINT("set consume: the call", jobs[0].result);
    PRINT("set consume: entry 0 bits", jobs[0].results[0].resultPattern);
    PRINT("set consume: entry 0 user data", (int)jobs[0].results[0].userData);
    PRINT("set consume: E's pattern after", pattern_of(e1));
    delete_events();
}

// An AND wait is still there after e1 is deleted, and times out with the delete entry for e1
static void delete_then_timeout(void) {
    create_manual_events();
    set_job(0, EVENT_WAIT_MODE_AND, SHORT_TIMEOUT);
    jobs[0].events[0] = (WaitEvent){ e1, EVENT_BIT_A };
    jobs[0].events[1] = (WaitEvent){ e2, EVENT_BIT_A };
    const SceUID thread = start_waiter(0);
    sceKernelDeleteSimpleEvent(e1);
    const int still_after_delete = still_waiting(thread);
    join_waiter(thread);
    PRINT("delete then timeout: T still waits after the delete", still_after_delete);
    PRINT("delete then timeout: the call", jobs[0].result);
    PRINT("delete then timeout: entry 0 is for a", jobs[0].results[0].eventId == e1);
    PRINT("delete then timeout: entry 0 result", jobs[0].results[0].result);
    PRINT("delete then timeout: entry 0 bits", jobs[0].results[0].resultPattern);
    PRINT("delete then timeout: entry 0 user data", (int)jobs[0].results[0].userData);
    sceKernelDeleteSimpleEvent(e2);
}

// Once a wait ends, each event it listed drops only by that wait's nodes
static void counts_after_one_wait(void) {
    e1 = sceKernelCreateSimpleEvent("e1", EVENT_ATTR_AUTO_RESET, 0, NULL);
    e2 = sceKernelCreateSimpleEvent("e2", EVENT_ATTR_AUTO_RESET, 0, NULL);
    set_job(0, EVENT_WAIT_MODE_OR, WAIT_LIMIT);
    jobs[0].events[0] = (WaitEvent){ e1, EVENT_BIT_A };
    jobs[0].events[1] = (WaitEvent){ e2, EVENT_BIT_B };
    set_job(1, EVENT_WAIT_MODE_OR, WAIT_LIMIT);
    jobs[1].events[0] = (WaitEvent){ e1, EVENT_BIT_A };
    jobs[1].events[1] = (WaitEvent){ e1, EVENT_BIT_A };
    const SceUID first = start_waiter(0);
    const SceUID second = start_waiter(1);
    sceKernelSetEvent(e2, EVENT_BIT_B, 0x44);
    join_waiter(first);
    PRINT("counts after one wait: after A ends: E1 waiting threads", waiters_of(e1));
    PRINT("counts after one wait: after A ends: E2 waiting threads", waiters_of(e2));
    sceKernelSetEvent(e1, EVENT_BIT_A, 0x55);
    join_waiter(second);
    PRINT("counts after one wait: after B ends: E1 waiting threads", waiters_of(e1));
    delete_events();
}

// A set, a pulse and a cancel with bit 0x10000 are refused. The sets of the other bits follow,
// and each is cleared again after it.
static void pattern_bits(void) {
    create_manual_events();
    const int set_refused = sceKernelSetEvent(e1, 0x10000, 0);
    const int pulse_refused = sceKernelPulseEvent(e1, 0x10000, 0);
    SceUInt32 cancel_count;
    sceClibMemset(&cancel_count, 0xAA, sizeof(cancel_count));
    const int cancel_refused = sceKernelCancelEventWithSetPattern(e1, 0x10000, CANCEL_USER_DATA, &cancel_count);
    const SceUInt32 pattern_after = pattern_of(e1);
    PRINT("pattern bits: set 0x10000", set_refused);
    PRINT("pattern bits: pulse 0x10000", pulse_refused);
    PRINT("pattern bits: cancel with set pattern 0x10000", cancel_refused);
    PRINT("pattern bits: cancel with set pattern 0x10000: the count it wrote", (int)cancel_count);
    PRINT("pattern bits: set 0x20000", sceKernelSetEvent(e1, 0x20000, 0));
    sceKernelClearEvent(e1, 0);
    PRINT("pattern bits: set 0x80000", sceKernelSetEvent(e1, 0x80000, 0));
    sceKernelClearEvent(e1, 0);
    PRINT("pattern bits: set 0x00800000", sceKernelSetEvent(e1, 0x00800000, 0));
    sceKernelClearEvent(e1, 0);
    PRINT("pattern bits: E's pattern after", pattern_after);
    delete_events();
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);

    no_match();
    scan_consume();
    set_consume();
    delete_then_timeout();
    counts_after_one_wait();
    // Last, since it has the most checks
    pattern_bits();

    test_exit();
    return 0;
}
