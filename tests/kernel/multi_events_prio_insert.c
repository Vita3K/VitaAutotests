// Where a multiple wait goes in the queue of each event it waits on, when it starts waiting and when
// its priority changes. The events are auto reset simple events with SCE_KERNEL_ATTR_THREAD_PRIO,
// except in the FIFO case, which has no priority attribute. F is never set, except in the last case.
// A waiter goes behind the waiters of equal priority and ahead of the first waiter with a greater
// priority number. A priority change moves the wait the same way. Every thread runs on core 0, with
// the main thread at 0x60 above the waiters, so a waiter runs only when the main thread blocks in a
// join. Waiters record who they are into woke, as 0xA for S, 0xB for L and 0xC for M, in the order
// they wake. Cases:
// - M queued ahead: L at 0x90 waits for A on E, then M at 0x80 waits with OR on E (A) and F (A),
//   then S at 0x80 waits for A on E. Two sets of E, then E is cancelled and L's wait is read.
// - M behind an equal: S at 0x80 waits for A on E, then M at 0x80 waits with the same OR wait.
// - M raised to equal S: S at 0x80 waits first, then M at 0x90 with the same OR wait, then L at
//   0x88 waits for A on E, and M is raised to 0x80. M moves ahead of L, so the second set ends M and
//   L keeps waiting. Then E is cancelled and L's wait is read.
// - M lowered: M at 0x80 waits first, then S at 0x88, and M is lowered to 0xA0.
// - A twice, M raised: S at 0x88 waits for A on E, then M at 0x90 waits with AND on E (A) twice, and
//   M is raised to 0x80. The first set reaches only M's first node, and the second set completes M,
//   so both nodes of M moved. Then E is cancelled and S's wait is read.
// - FIFO, M queued ahead: the M queued ahead case with events without the priority attribute, where
//   L is served first and M keeps waiting.
// - AND, E ended, M raised: S at 0x88 waits for A on F, then M at 0x90 waits with AND on E (A) and F
//   (A). E is set, M is raised to 0x80, F is set, and then F is cancelled. The set of E ends none of
//   M's waits, and the set of F ends M, which now runs ahead of S.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define MULTI_EVENTS_WAIT_ID ((SceUID)0x80000000)

// Each wait gets three times the test's wait limit, so a wait that stays queued still ends
#define WAIT_LIMIT (3 * TEST_WAIT_US)

// Who a waiter is, as recorded in woke
#define WHO_S 0xA
#define WHO_L 0xB
#define WHO_M 0xC

static SceUID e, f;
static WaitEvent m_list[2];
static SceUInt32 m_mode;
static ResultEvent m_results[2];
static volatile int m_call;
static volatile int s_result, l_result;
static volatile int woken_count;
static volatile int woke[3];

// Records who woke, in order
static void record(int who) {
    const int n = __atomic_fetch_add(&woken_count, 1, __ATOMIC_SEQ_CST);
    if (n < 3)
        woke[n] = who;
}

// What a single waiter waits for, and who it is
typedef struct Single {
    SceUID event;
    int who;
} Single;

// Waits for EVENT_BIT_A of its event alone, and keeps the result for S or L
static int single_waiter(SceSize args, void *argp) {
    (void)args;
    const Single *single = argp;
    SceUInt32 timeout = WAIT_LIMIT;
    SceUInt32 pattern;
    SceUInt64 user_data;
    const int result = sceKernelWaitEvent(single->event, EVENT_BIT_A, &pattern, &user_data, &timeout);
    if (single->who == WHO_S)
        s_result = result;
    else
        l_result = result;
    record(single->who);
    return 0;
}

// Waits on m_list with m_mode, and keeps the call's result and the entries
static int multi_waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = WAIT_LIMIT;
    m_call = sceKernelWaitMultipleEvents(m_list, 2, m_mode, m_results, &timeout);
    record(WHO_M);
    return 0;
}

// Starts a single waiter for who on event at prio on core 0, and returns once it is in its wait
static SceUID start_single_on(SceUID event, int who, SceUInt32 prio) {
    Single single = { event, who };
    const SceUID thread = sceKernelCreateThread("single", single_waiter, prio, 0x4000, 0,
                                                SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(thread, sizeof(single), &single);
    test_wait_until_waiting(thread);
    return thread;
}

// Starts a single waiter for who on e at prio on core 0, and returns once it is in its wait
static SceUID start_single(int who, SceUInt32 prio) {
    return start_single_on(e, who, prio);
}

// Starts the multiple waiter at prio on core 0, and returns once it is in its wait
static SceUID start_multi(SceUInt32 prio) {
    const SceUID thread = sceKernelCreateThread("multi", multi_waiter, prio, 0x4000, 0,
                                                SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(thread, 0, NULL);
    test_wait_until_waiting(thread);
    return thread;
}

// Creates e and f as auto reset events with attr, and clears what the waiters record
static void create_events(SceUInt32 attr) {
    s_result = 0xDEAD;
    l_result = 0xDEAD;
    woken_count = 0;
    for (int i = 0; i < 3; i++)
        woke[i] = 0;
    e = sceKernelCreateSimpleEvent("e", attr | EVENT_ATTR_AUTO_RESET, 0, NULL);
    f = sceKernelCreateSimpleEvent("f", attr | EVENT_ATTR_AUTO_RESET, 0, NULL);
}

static void delete_events(void) {
    sceKernelDeleteSimpleEvent(e);
    sceKernelDeleteSimpleEvent(f);
}

// Sets the multiple wait to e (A) and second (A) with mode, and clears its results
static void set_multi(SceUInt32 mode, SceUID second) {
    m_mode = mode;
    m_list[0] = (WaitEvent){ e, EVENT_BIT_A };
    m_list[1] = (WaitEvent){ second, EVENT_BIT_A };
    sceClibMemset(m_results, 0xAA, sizeof(m_results));
    m_call = 0xDEAD;
}

// Sets e with A
static void set_e(void) {
    sceKernelSetEvent(e, EVENT_BIT_A, 0);
}

// Returns whether a single waiter is still waiting for A on event
static int single_waits_on(SceUID thread, SceUID event) {
    return test_in_wait(thread, WAIT_TYPE_EVENT, event);
}

// Returns whether a single waiter is still waiting for A on e
static int single_waits(SceUID thread) {
    return single_waits_on(thread, e);
}

// Sets f with A
static void set_f(void) {
    sceKernelSetEvent(f, EVENT_BIT_A, 0);
}

// Returns the number of threads waiting on the event, as its info reports them
static SceUInt32 waiters_of(SceUID event) {
    EventInfo info = { .size = sizeof(info), .numWaitThreads = 0xDEAD };
    sceKernelGetEventInfo(event, &info);
    return info.numWaitThreads;
}

// Returns the current priority of thread, or 0xDEAD if its info can't be read
static int priority_of(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    if (sceKernelGetThreadInfo(thread, &info) < 0)
        return 0xDEAD;
    return info.currentPriority;
}

// Returns whether the multiple waiter is still in its wait
static int multi_waits(SceUID thread) {
    return test_in_wait(thread, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID);
}

// Waits for thread to end, for at most WAIT_LIMIT, then deletes it
static void join_waiter(SceUID thread) {
    SceUInt32 timeout = WAIT_LIMIT;
    sceKernelWaitThreadEnd(thread, NULL, &timeout);
    sceKernelDeleteThread(thread);
}

// M queued at 0x80 behind L at 0x90 and ahead of S at 0x80
static void case_m_queued_ahead(void) {
    create_events(SCE_KERNEL_ATTR_THREAD_PRIO);
    set_multi(EVENT_WAIT_MODE_OR, f);
    const SceUID l = start_single(WHO_L, 0x90);
    const SceUID m = start_multi(0x80);
    const SceUID s = start_single(WHO_S, 0x80);
    set_e();
    PRINTF(multi_waits(m), "M queued ahead: M still waits after the first set");
    PRINTF(single_waits(s), "M queued ahead: S still waits after the first set");
    PRINTF(single_waits(l), "M queued ahead: L still waits after the first set");
    join_waiter(m);
    PRINTF(m_call, "M queued ahead: M's call");
    PRINTF(m_results[0].eventId == e, "M queued ahead: M's entry 0 is for E");
    set_e();
    PRINTF(single_waits(s), "M queued ahead: S still waits after the second set");
    PRINTF(single_waits(l), "M queued ahead: L still waits after the second set");
    sceKernelCancelEvent(e, NULL);
    join_waiter(s);
    join_waiter(l);
    PRINTF(l_result, "M queued ahead: L's wait");
    delete_events();
}

// M at 0x80 queued behind S at 0x80 that waits first
static void case_m_behind_equal(void) {
    create_events(SCE_KERNEL_ATTR_THREAD_PRIO);
    set_multi(EVENT_WAIT_MODE_OR, f);
    const SceUID s = start_single(WHO_S, 0x80);
    const SceUID m = start_multi(0x80);
    set_e();
    PRINTF(single_waits(s), "M behind an equal: S still waits after the first set");
    PRINTF(multi_waits(m), "M behind an equal: M still waits after the first set");
    join_waiter(s);
    set_e();
    PRINTF(multi_waits(m), "M behind an equal: M still waits after the second set");
    join_waiter(m);
    PRINTF(m_call, "M behind an equal: M's call");
    delete_events();
}

// M at 0x90 is raised to 0x80, from behind L at 0x88 to behind S at 0x80
static void case_m_raised_to_equal(void) {
    const char *name = "M raised to equal S";
    create_events(SCE_KERNEL_ATTR_THREAD_PRIO);
    set_multi(EVENT_WAIT_MODE_OR, f);
    const SceUID s = start_single(WHO_S, 0x80);
    const SceUID m = start_multi(0x90);
    const SceUID l = start_single(WHO_L, 0x88);
    const int raised = sceKernelChangeThreadPriority(m, 0x80);
    PRINTF(raised, "%s: raise M", name);
    set_e();
    PRINTF(single_waits(s), "%s: S still waits after the first set", name);
    PRINTF(multi_waits(m), "%s: M still waits after the first set", name);
    PRINTF(single_waits(l), "%s: L still waits after the first set", name);
    set_e();
    PRINTF(multi_waits(m), "%s: M still waits after the second set", name);
    PRINTF(single_waits(l), "%s: L still waits after the second set", name);
    join_waiter(s);
    join_waiter(m);
    PRINTF(m_call, "%s: M's call", name);
    PRINTF(m_results[0].eventId == e, "%s: M's entry 0 is for E", name);
    sceKernelCancelEvent(e, NULL);
    join_waiter(l);
    PRINTF(l_result, "%s: L's wait", name);
    delete_events();
}

// M at 0x80 is lowered to 0xA0 behind S at 0x88
static void case_m_lowered(void) {
    const char *name = "M lowered";
    create_events(SCE_KERNEL_ATTR_THREAD_PRIO);
    set_multi(EVENT_WAIT_MODE_OR, f);
    const SceUID m = start_multi(0x80);
    const SceUID s = start_single(WHO_S, 0x88);
    const int lowered = sceKernelChangeThreadPriority(m, 0xA0);
    PRINTF(lowered, "%s: lower M", name);
    set_e();
    PRINTF(single_waits(s), "%s: S still waits after the first set", name);
    PRINTF(multi_waits(m), "%s: M still waits after the first set", name);
    set_e();
    PRINTF(multi_waits(m), "%s: M still waits after the second set", name);
    join_waiter(s);
    join_waiter(m);
    delete_events();
}

// M waits on E twice with AND, and is raised to 0x80 ahead of S at 0x88
static void case_a_twice_m_raised(void) {
    const char *name = "A twice, M raised";
    create_events(SCE_KERNEL_ATTR_THREAD_PRIO);
    const SceUID s = start_single(WHO_S, 0x88);
    set_multi(EVENT_WAIT_MODE_AND, e);
    const SceUID m = start_multi(0x90);
    sceKernelChangeThreadPriority(m, 0x80);
    set_e();
    PRINTF(multi_waits(m), "%s: M still waits after the first set", name);
    PRINTF(single_waits(s), "%s: S still waits after the first set", name);
    set_e();
    PRINTF(multi_waits(m), "%s: M still waits after the second set", name);
    PRINTF(single_waits(s), "%s: S still waits after the second set", name);
    join_waiter(m);
    PRINTF(m_call, "%s: M's call", name);
    sceKernelCancelEvent(e, NULL);
    join_waiter(s);
    PRINTF(s_result, "%s: S's wait", name);
    delete_events();
}

// The queued ahead case with FIFO events, where L is served first and M keeps waiting
static void case_fifo_m_queued_ahead(void) {
    const char *name = "FIFO, M queued ahead";
    create_events(0);
    set_multi(EVENT_WAIT_MODE_OR, f);
    const SceUID l = start_single(WHO_L, 0x90);
    const SceUID m = start_multi(0x80);
    set_e();
    PRINTF(single_waits(l), "%s: L still waits after the first set", name);
    PRINTF(multi_waits(m), "%s: M still waits after the first set", name);
    sceKernelCancelEvent(e, NULL);
    join_waiter(m);
    join_waiter(l);
    delete_events();
}

// S at 0x88 waits for A on F, then M at 0x90 waits with AND on E (A) and F (A). E is set, M is raised
// to 0x80, F is set, and F is cancelled
static void case_and_e_ended_m_raised(void) {
    const char *name = "AND, E ended, M raised";
    create_events(SCE_KERNEL_ATTR_THREAD_PRIO);
    set_multi(EVENT_WAIT_MODE_AND, f);
    const SceUID s = start_single_on(f, WHO_S, 0x88);
    const SceUID m = start_multi(0x90);
    set_e();
    PRINTF(multi_waits(m), "%s: M still waits after E", name);
    const int raised = sceKernelChangeThreadPriority(m, 0x80);
    PRINTF(raised, "%s: raise M", name);
    PRINTF(waiters_of(e), "%s: E waiting", name);
    PRINTF(waiters_of(f), "%s: F waiting", name);
    set_f();
    PRINTF(multi_waits(m), "%s: M still waits after F", name);
    PRINTF(single_waits_on(s, f), "%s: S still waits", name);
    const int m_priority = priority_of(m);
    join_waiter(m);
    PRINTF(m_call, "%s: M's call", name);
    PRINTF(m_results[0].eventId == e, "%s: entry 0 is for E", name);
    PRINTF(m_results[1].eventId == f, "%s: entry 1 is for F", name);
    PRINTF(m_priority, "%s: M priority", name);
    sceKernelCancelEvent(f, NULL);
    join_waiter(s);
    PRINTF(s_result, "%s: S's wait", name);
    delete_events();
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);

    case_m_queued_ahead();
    case_m_behind_equal();
    case_m_raised_to_equal();
    case_m_lowered();
    case_a_twice_m_raised();
    case_fifo_m_queued_ahead();
    case_and_e_ended_m_raised();

    test_exit();
    return 0;
}
