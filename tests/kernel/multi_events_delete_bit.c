// How a wait on several events ends when one of them, X, is deleted. Two waits, M1 and M2, wait with
// OR on X and on the manual reset simple event F. M1 also waits for the delete bit 0x8 of X, and M2
// waits only for the own bit of X. X is a timer that is never started, a message pipe, or a manual
// reset simple event. The main thread runs on core 0 at 0x60, and the waiters at 0xB0 on core 0, so
// they only run when the main thread blocks. M2 starts once M1 is in its wait. The cases:
// - timer, pipe, simple event: X is deleted while M1 and M2 wait. Both waits end with an entry for X.
//   M1's entry has the main thread's ID in the high half of its user data and the process ID in the
//   low half, and M2's entry has neither.
// - timer, AND: M1 waits with AND on the timer's delete bit and F. The timer is deleted, and M1 is
//   still waiting. F is then set with user data 0x22, which ends the wait with an entry for each.
// Each wait ends by its timeout at the latest, so a wrong implementation can't hang the test.
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
#define MULTI_EVENTS_WAIT_ID ((SceUID)0x80000000)

// Each wait gets three times the test's wait limit, so a wait that stays queued still ends
#define WAIT_LIMIT (3 * TEST_WAIT_US)

// The kinds of X
#define KIND_TIMER 0
#define KIND_PIPE 1
#define KIND_EVENT 2

#define PIPE_SIZE 64

// What one waiter waits for, and what it gets back
typedef struct Waiter {
    WaitEvent events[2];
    SceUInt32 mode;
    ResultEvent results[2];
    SceInt32 call;
} Waiter;

static SceUID main_id, process_id;
static SceUID x, f;
static Waiter m1, m2;

// Waits on the events of w, with a timeout of WAIT_LIMIT
static void run_wait(Waiter *w) {
    SceUInt32 timeout = WAIT_LIMIT;
    w->call = sceKernelWaitMultipleEvents(w->events, 2, w->mode, w->results, &timeout);
}

static int wait_m1(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    run_wait(&m1);
    return 0;
}

static int wait_m2(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    run_wait(&m2);
    return 0;
}

// Starts entry on core 0 at WAITER_PRIORITY, and returns once it is in its wait
static SceUID start_waiter(SceKernelThreadEntry entry) {
    const SceUID thread = sceKernelCreateThread("waiter", entry, WAITER_PRIORITY, 0x4000, 0,
                                                SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(thread, 0, NULL);
    test_wait_until_waiting(thread);
    return thread;
}

// Sets w to wait on x with x_bit and on f with EVENT_BIT_A, in mode, and clears its results
static void set_wait(Waiter *w, SceUInt32 x_bit, SceUInt32 mode) {
    w->mode = mode;
    w->events[0] = (WaitEvent){ x, x_bit };
    w->events[1] = (WaitEvent){ f, EVENT_BIT_A };
    sceClibMemset(w->results, 0xAA, sizeof(w->results));
    w->call = 0xDEAD;
}

static SceUID create_x(int kind) {
    if (kind == KIND_TIMER)
        return sceKernelCreateTimer("timer", 0, NULL);
    if (kind == KIND_PIPE)
        return sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, PIPE_SIZE, NULL);
    return sceKernelCreateSimpleEvent("event", EVENT_ATTR_MANUAL_RESET, 0, NULL);
}

// Returns the bit that waits on X use for X itself
static SceUInt32 own_bit(int kind) {
    if (kind == KIND_TIMER)
        return EVENT_TIMER;
    if (kind == KIND_PIPE)
        return EVENT_IN;
    return EVENT_BIT_A;
}

static int delete_x(int kind) {
    if (kind == KIND_TIMER)
        return sceKernelDeleteTimer(x);
    if (kind == KIND_PIPE)
        return sceKernelDeleteMsgPipe(x);
    return sceKernelDeleteSimpleEvent(x);
}

// Returns 1 for X, 2 for F, or 0 for another UID
static int which_event(SceUID id) {
    if (id == x)
        return 1;
    return id == f ? 2 : 0;
}

// Prints the call's count and the entries it filled, each as X or F, with its result, bits and user data
static void print_wait(const char *name, const char *who, const Waiter *w) {
    PRINTF(w->call, "%s: %s call", name, who);
    for (int i = 0; i < 2 && i < w->call; i++) {
        const ResultEvent *r = &w->results[i];
        PRINTF(which_event(r->eventId), "%s: %s entry %d is X (1) or F (2)", name, who, i);
        PRINTF(r->result, "%s: %s entry %d result", name, who, i);
        PRINTF(r->resultPattern, "%s: %s entry %d bits", name, who, i);
        const int high_is_main = (SceUInt32)(r->userData >> 32) == (SceUInt32)main_id;
        const int low_is_process = (SceUInt32)r->userData == (SceUInt32)process_id;
        PRINTF(high_is_main, "%s: %s entry %d user data high half is the main thread", name, who, i);
        PRINTF(low_is_process, "%s: %s entry %d user data low half is the process", name, who, i);
        // The low half is printed only when it holds no ID, so the output doesn't depend on UIDs
        if (!high_is_main && !low_is_process)
            PRINTF((int)r->userData, "%s: %s entry %d user data", name, who, i);
    }
}

// Waits with OR on X and F from M1 and then M2, deletes X, and prints how both waits end
static void or_case(const char *name, int kind) {
    x = create_x(kind);
    f = sceKernelCreateSimpleEvent("f", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    set_wait(&m1, own_bit(kind) | EVENT_DELETE, EVENT_WAIT_MODE_OR);
    const SceUID t1 = start_waiter(wait_m1);
    set_wait(&m2, own_bit(kind), EVENT_WAIT_MODE_OR);
    const SceUID t2 = start_waiter(wait_m2);
    PRINTF(delete_x(kind), "%s: delete", name);
    test_join_thread(t1);
    test_join_thread(t2);
    print_wait(name, "M1", &m1);
    print_wait(name, "M2", &m2);
    sceKernelDeleteSimpleEvent(f);
}

// Waits with AND on the timer's delete bit and F, deletes the timer, then sets F
static void timer_and_case(void) {
    const char *name = "timer, AND";
    x = create_x(KIND_TIMER);
    f = sceKernelCreateSimpleEvent("f", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    set_wait(&m1, EVENT_DELETE, EVENT_WAIT_MODE_AND);
    const SceUID t1 = start_waiter(wait_m1);
    PRINTF(sceKernelDeleteTimer(x), "%s: DeleteTimer", name);
    PRINTF(test_in_wait(t1, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID), "%s: still waits", name);
    PRINTF(sceKernelSetEvent(f, EVENT_BIT_A, 0x22), "%s: set F", name);
    test_join_thread(t1);
    print_wait(name, "M1", &m1);
    sceKernelDeleteSimpleEvent(f);
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);
    main_id = sceKernelGetThreadId();
    process_id = sceKernelGetProcessId();

    or_case("timer", KIND_TIMER);
    or_case("pipe", KIND_PIPE);
    or_case("simple event", KIND_EVENT);
    timer_and_case();

    test_exit();
    return 0;
}
