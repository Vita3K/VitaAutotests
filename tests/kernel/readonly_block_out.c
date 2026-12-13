// Thread, sync and memory block calls that write a value for the app, given a block the app can
// only read for it, as readonly_out_values does with a block opened read only. The memory is a
// 4 KiB USER_MAIN_R block. The kernel doesn't clear such a block, so the test keeps a copy of its
// first 64 words from before each call, and a word that differs from the copy after the call is
// one the call wrote. Each case prints the result, whether the call changed any of those words, and
// what the call did to its object anyway. The cases, each on fresh objects:
// - sceKernelGetMemBlockBase with the block's own UID
// - an event flag poll that ends at once and clears, with the bits in the block
// - a semaphore cancel with the number of waiters in the block
// - the timer's time and base, sceKernelGetSystemTime, and the exit status of an ended thread
// - the exit status again into writable memory
// The app itself never writes to the block, since that faults.
//
// On a PS Vita TV on firmware 3.65 every call into the block fails with 0x80022005
// (INVALID_MEMORY_ACCESS) and writes nothing, but the poll still clears the bits and the cancel
// still sets the count. The exit status call works into writable memory after.
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define KIB 0x400
#define WORDS 64
#define STATUS 0x1234

// Writes the system time to time, as sceKernelGetSystemTimeWide returns it
int sceKernelGetSystemTime(SceKernelSysClock *time);

static const volatile SceUInt32 *words;
static SceUInt32 before[WORDS];
static void *readable;

static int ends_with_status(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return STATUS;
}

// Whether any word differs from the copy, which then takes the words as they are now
static int changed(void) {
    int any = 0;
    for (int i = 0; i < WORDS; i++) {
        any |= words[i] != before[i];
        before[i] = words[i];
    }
    return any;
}

// Prints the result of a call into the block and whether it changed the words
static void print_call(const char *name, int result) {
    PRINTF(result, "%s", name);
    PRINTF(changed(), "%s: the words changed", name);
}

int main(void) {
    const SceUID block = sceKernelAllocMemBlock("read only", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_R, 4 * KIB, NULL);
    PRINT("allocate the block", test_created(block));
    // The base goes to a local, since the block can't take it
    if (block < 0 || sceKernelGetMemBlockBase(block, &readable) < 0) {
        PRINT("no block to give the calls", 1);
        if (block >= 0)
            sceKernelFreeMemBlock(block);
        test_exit();
        return 0;
    }
    words = readable;
    for (int i = 0; i < WORDS; i++)
        before[i] = words[i];

    print_call("the block's base into it", sceKernelGetMemBlockBase(block, readable));

    const SceUID flag = sceKernelCreateEventFlag("ro block", 0, 0x3, NULL);
    print_call("poll a flag with clear, the bits into it",
        sceKernelPollEventFlag(flag, 0x1, SCE_EVENT_WAITOR | SCE_EVENT_WAITCLEAR, readable));
    SceKernelEventFlagInfo flag_info = { .size = sizeof(flag_info) };
    sceKernelGetEventFlagInfo(flag, &flag_info);
    PRINT("poll a flag with clear, the bits into it: the pattern after", flag_info.currentPattern);
    sceKernelDeleteEventFlag(flag);

    const SceUID sema = sceKernelCreateSema("ro block", 0, 1, 8, NULL);
    print_call("cancel a semaphore, the waiters into it", sceKernelCancelSema(sema, 5, readable));
    SceKernelSemaInfo sema_info = { .size = sizeof(sema_info) };
    sceKernelGetSemaInfo(sema, &sema_info);
    PRINT("cancel a semaphore, the waiters into it: the count after", sema_info.currentCount);
    sceKernelDeleteSema(sema);

    const SceUID timer = sceKernelCreateTimer("ro block", 0, NULL);
    print_call("timer time into it", sceKernelGetTimerTime(timer, readable));
    print_call("timer base into it", sceKernelGetTimerBase(timer, readable));
    sceKernelDeleteTimer(timer);

    print_call("system time into it", sceKernelGetSystemTime(readable));

    const SceUID thread = sceKernelCreateThread("ro block", ends_with_status, 0x10000100, 0x10000, 0, 0, NULL);
    sceKernelStartThread(thread, 0, NULL);
    sceKernelWaitThreadEnd(thread, NULL, NULL);
    print_call("exit status into it", sceKernelGetThreadExitStatus(thread, readable));
    int status = 0;
    PRINT("exit status into writable memory after", sceKernelGetThreadExitStatus(thread, &status));
    PRINT("exit status into writable memory after: the status", status);
    sceKernelDeleteThread(thread);

    PRINT("free the block", sceKernelFreeMemBlock(block));
    test_exit();
    return 0;
}
