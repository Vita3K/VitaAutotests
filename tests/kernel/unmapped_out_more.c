// Thread manager calls that write a count or take a lightweight condition variable work area,
// given an address that no memory block maps for the app. The address is the base of a 64 KiB
// USER_RW block freed right before the call, which is then in no block, as the test checks first
// with sceKernelFindMemBlockByAddr. Nothing that could make a block runs between the free and the
// call, so every object is made before. This continues unmapped_out. Each case prints the result,
// and for a call that changes its object what it did anyway, read back after the call. The cases:
// - sceKernelCancelEvent with the count there, and the event's pattern after
// - sceKernelCancelEventWithSetPattern with the count there, and the event's pattern after
// - sceKernelCancelMutex with the count there, and the mutex's lock count after
// - the lightweight condition variable calls with the work area there: create, delete, signal,
//   signal all and a wait with a lightweight mutex that the thread holds, and whether the thread
//   still holds it after the wait. A create with a valid work area but the mutex there is added.
// sceKernelGetThreadRunStatus is left out, since the user library reads the size field of the
// struct before the system call, so a struct in no block crashes the app in the library.
//
// On a PS Vita TV on firmware 3.65 the freed block's base is in no block (0x80022007, VA2PA_FAULT),
// and every call here fails with 0x80022005 (INVALID_MEMORY_ACCESS). The cancels are done anyway:
// the event keeps its pattern or takes the one to set, and the mutex gets the count given. The
// lightweight condition variable calls fail the same way, and a failed wait leaves the lightweight
// mutex held by the thread.
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define KIB 0x400

// Allocates a block and frees it, and returns its base, which is in no block until the next
// allocation
static void *unmapped(void) {
    const SceUID block
        = sceKernelAllocMemBlock("unmapped more", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 64 * KIB, NULL);
    void *base = NULL;
    sceKernelGetMemBlockBase(block, &base);
    sceKernelFreeMemBlock(block);
    return base;
}

static SceUInt32 event_pattern(SceUID event) {
    SceUInt32 pattern = 0xDEAD;
    sceKernelGetEventPattern(event, &pattern);
    return pattern;
}

static int mutex_count(SceUID mutex) {
    SceKernelMutexInfo info = { .size = sizeof(info), .currentCount = 0xDEAD };
    sceKernelGetMutexInfo(mutex, &info);
    return info.currentCount;
}

static void event_cases(void) {
    SceUID event = sceKernelCreateSimpleEvent("unmapped more", 0, EVENT_BIT_A, NULL);
    PRINT("cancel an event, the count there", sceKernelCancelEvent(event, unmapped()));
    PRINT("cancel an event, the count there: the pattern after", event_pattern(event));
    sceKernelDeleteSimpleEvent(event);

    event = sceKernelCreateSimpleEvent("unmapped more", 0, EVENT_BIT_A, NULL);
    PRINT("cancel an event with a pattern to set, the count there",
        sceKernelCancelEventWithSetPattern(event, EVENT_BIT_B, 0, unmapped()));
    PRINT("cancel an event with a pattern to set, the count there: the pattern after",
        event_pattern(event));
    sceKernelDeleteSimpleEvent(event);
}

static void mutex_cases(void) {
    const SceUID mutex = sceKernelCreateMutex("unmapped more", 0, 1, NULL);
    PRINT("cancel a mutex to 0, the count there", sceKernelCancelMutex(mutex, 0, unmapped()));
    PRINT("cancel a mutex to 0, the count there: the lock count after", mutex_count(mutex));
    sceKernelDeleteMutex(mutex);
}

static void lw_cond_cases(void) {
    static SceKernelLwMutexWork mutex;
    static SceKernelLwCondWork cond;
    sceKernelCreateLwMutex(&mutex, "unmapped more", 0, 0, NULL);

    PRINT("create a condition with the work area there",
        sceKernelCreateLwCond((SceKernelLwCondWork *)unmapped(), "c", 0, &mutex, NULL));
    PRINT("create a condition with the mutex there",
        sceKernelCreateLwCond(&cond, "c", 0, (SceKernelLwMutexWork *)unmapped(), NULL));
    PRINT("delete a condition with the work area there",
        sceKernelDeleteLwCond((SceKernelLwCondWork *)unmapped()));
    PRINT("signal a condition with the work area there",
        sceKernelSignalLwCond((SceKernelLwCondWork *)unmapped()));
    PRINT("signal all with the work area there",
        sceKernelSignalLwCondAll((SceKernelLwCondWork *)unmapped()));

    sceKernelLockLwMutex(&mutex, 1, NULL);
    unsigned int timeout = TEST_WAIT_US;
    PRINT("wait on a condition with the work area there",
        sceKernelWaitLwCond((SceKernelLwCondWork *)unmapped(), &timeout));
    PRINT("wait on a condition with the work area there: the unlock of the mutex after",
        sceKernelUnlockLwMutex(&mutex, 1));
    sceKernelDeleteLwMutex(&mutex);
}

int main(void) {
    PRINT("find the base of a freed block", sceKernelFindMemBlockByAddr(unmapped(), 0));

    event_cases();
    mutex_cases();
    lw_cond_cases();

    test_exit();
    return 0;
}
