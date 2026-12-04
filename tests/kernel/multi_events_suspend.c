// What a ForVM suspend does to a multiple event wait. W waits on core 0 with the VM attribute, and
// the main thread, on core 1, suspends it, then sets an event or only looks at W, and resumes W.
// The cases:
// - set while suspended: a set of E1 ends the wait while W is suspended. W's call doesn't return
//   before the resume, but the results are already written then. After the resume W's call returns
//   1 with the entry for E1.
// - no set: the suspend doesn't end the wait. W keeps its wait type and status while suspended and
//   waits again after the resume, and then a set of E2 ends its call with 1.
// After a set the main thread waits for W to settle with a poll of its status, not a fixed delay.
// With no set W stays in its wait, so the main thread reads its status at once.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xA0
#define WAIT_ID ((SceUID)0x80000000)

// How long the main thread polls W's status to settle, in 1 ms steps
#define SETTLE_STEPS 3000
// How long the main thread polls for W to wait again after a resume, in 1 ms steps
#define WAIT_AGAIN_STEPS 1000

static SceUID e1, e2;
static WaitEvent events[2];
static ResultEvent entries[2];
static volatile int result;

// Waits on both events with OR, and the call's result goes to result
static int waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = 3 * TEST_WAIT_US;
    result = sceKernelWaitMultipleEvents(events, 2, EVENT_WAIT_MODE_OR, entries, &timeout);
    return 0;
}

// Returns whether the size bytes at p are all still 0xAA
static int bytes_untouched(const void *p, SceSize size) {
    const unsigned char *bytes = (const unsigned char *)p;
    for (SceSize i = 0; i < size; i++) {
        if (bytes[i] != 0xAA)
            return 0;
    }
    return 1;
}

// Polls the status of thread every 1 ms until it is out of its wait and neither running nor ready,
// or until SETTLE_STEPS steps pass, and returns its info
static SceKernelThreadInfo settle(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    for (int i = 0; i < SETTLE_STEPS; i++) {
        sceKernelGetThreadInfo(thread, &info);
        if (info.waitType == 0 && !(info.status & (SCE_THREAD_RUNNING | SCE_THREAD_READY)))
            break;
        sceKernelDelayThread(1000);
    }
    sceKernelGetThreadInfo(thread, &info);
    return info;
}

// Polls for up to WAIT_AGAIN_STEPS ms until thread is in the multiple event wait, and returns whether it is
static int wait_again(SceUID thread) {
    for (int i = 0; i < WAIT_AGAIN_STEPS && !test_in_wait(thread, WAIT_TYPE_MP_EVENTS, WAIT_ID); i++)
        sceKernelDelayThread(1000);
    return test_in_wait(thread, WAIT_TYPE_MP_EVENTS, WAIT_ID);
}

// Starts W with the VM attribute on core 0, and returns once it is in its wait
static SceUID start_waiter(void) {
    const SceUID w = sceKernelCreateThread("w", waiter, WAITER_PRIORITY, 0x4000, THREAD_ATTR_VM,
                                           SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(w, 0, NULL);
    TEST_WAIT_FOR(test_in_wait(w, WAIT_TYPE_MP_EVENTS, WAIT_ID));
    return w;
}

// Waits for W to end, for at most 3 wait limits, and deletes it
static void join_waiter(SceUID w) {
    SceUInt32 timeout = 3 * TEST_WAIT_US;
    sceKernelWaitThreadEnd(w, NULL, &timeout);
    sceKernelDeleteThread(w);
}

// Creates the two manual reset events, both unset, and lists A on each for W's wait
static void setup(void) {
    e1 = sceKernelCreateSimpleEvent("e1", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    e2 = sceKernelCreateSimpleEvent("e2", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    events[0] = (WaitEvent){ e1, EVENT_BIT_A };
    events[1] = (WaitEvent){ e2, EVENT_BIT_A };
    sceClibMemset(entries, 0xAA, sizeof(entries));
    result = 0xDEAD;
}

// Suspends W, sets E1 while it is suspended, and checks the results before W runs again
static void set_while_suspended(void) {
    setup();
    const SceUID w = start_waiter();
    sceKernelSuspendThreadForVM(w);
    sceKernelSetEvent(e1, EVENT_BIT_A, 0x11);
    const SceKernelThreadInfo info = settle(w);
    // W's call hasn't returned before the resume, so the results below are from the call itself
    PRINT("set while suspended: W's call returned before the resume", result != 0xDEAD);
    PRINT("set while suspended: W's status while suspended", info.status);
    PRINT("set while suspended: the results are untouched", bytes_untouched(entries, sizeof(entries)));
    sceKernelResumeThreadForVM(w);
    join_waiter(w);
    PRINT("W's call", result);
    PRINT("entry 0 is for E1", entries[0].eventId == e1);
    PRINT("entry 0 user data", (int)entries[0].userData);
    sceKernelDeleteSimpleEvent(e1);
    sceKernelDeleteSimpleEvent(e2);
}

// Suspends W with no set, looks at it, resumes it, and then sets E2 to end the call if it still waits
static void no_set(void) {
    setup();
    const SceUID w = start_waiter();
    sceKernelSuspendThreadForVM(w);
    SceKernelThreadInfo info = { .size = sizeof(info) };
    sceKernelGetThreadInfo(w, &info);
    PRINT("no set: W's wait type while suspended", info.waitType);
    PRINT("no set: W's status while suspended", info.status);
    sceKernelResumeThreadForVM(w);
    PRINT("W waits again after the resume", wait_again(w));
    sceKernelSetEvent(e2, EVENT_BIT_A, 0x22);
    join_waiter(w);
    PRINT("W's call", result);
    PRINT("entry 0 is for E2", entries[0].eventId == e2);
    sceKernelDeleteSimpleEvent(e1);
    sceKernelDeleteSimpleEvent(e2);
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_1);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 1 when it is next scheduled
    sceKernelDelayThread(1000);

    set_while_suspended();
    no_set();

    test_exit();
    return 0;
}
