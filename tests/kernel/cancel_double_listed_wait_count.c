// The count that sceKernelCancelEvent reports when one multiple event wait lists the same simple
// event twice. The wait lists the manual reset event E twice with EVENT_BIT_A, so it has two wait
// nodes on E. Thread M makes the wait with a 3 second timeout, the main thread waits until M is in
// the wait, then cancels E. Cases:
// - AND: both entries have to be ready
// - OR: any one ready entry ends the wait
// Every thread runs on core 0. M is at priority 0xB0, lower than the main thread at 0x60, so M
// can't run before the main thread blocks. The main thread prints the cancel and the count before
// it joins M, and the result of M's wait after the join.
//
// On a PS Vita TV on firmware 3.65 the cancel works in both modes. In AND mode it counts 2 and the
// wait returns 2. In OR mode it counts 1 and the wait returns 1, so the second node of an OR wait
// the first node already ended is not counted.
#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
// Long enough that the cancel is what ends the wait
#define WAIT_TIMEOUT_US 3000000
// Start value of the count and of the wait result, so a value nobody wrote shows up in the output
#define NOT_DONE 0xDEAD

static SceUID e;
static WaitEvent list[2];
static ResultEvent results[4];
static SceUInt32 wait_mode;
static volatile int wait_result;

// Waits on the list of E with the mode of the case
static int waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = WAIT_TIMEOUT_US;
    wait_result = sceKernelWaitMultipleEvents(list, 2, wait_mode, results, &timeout);
    return 0;
}

// Returns whether thread is in a multiple event wait
static int waits_multiple(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    return sceKernelGetThreadInfo(thread, &info) == 0 && info.waitType == WAIT_TYPE_MP_EVENTS;
}

// Runs one case with the wait mode, then prints the cancel result, the count and the wait result
static void run_case(const char *name, SceUInt32 mode) {
    e = sceKernelCreateSimpleEvent("e", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    list[0] = list[1] = (WaitEvent){ e, EVENT_BIT_A };
    wait_mode = mode;
    wait_result = NOT_DONE;

    const SceUID m = sceKernelCreateThread("waiter", waiter, WAITER_PRIORITY, 0x4000, 0,
                                           SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(m, 0, NULL);
    TEST_WAIT_FOR(waits_multiple(m));

    SceUInt32 count = NOT_DONE;
    const int cancel = sceKernelCancelEvent(e, &count);
    PRINTF(cancel, "%s: the cancel", name);
    PRINTF(count, "%s: the count", name);
    // M records its wait result when it wakes, so the result is read only after M has ended
    test_join_thread(m);
    PRINTF(wait_result, "%s: the wait", name);
    sceKernelDeleteSimpleEvent(e);
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);

    run_case("and mode, event listed twice", EVENT_WAIT_MODE_AND);
    run_case("or mode, event listed twice", EVENT_WAIT_MODE_OR);

    test_exit();
    return 0;
}
