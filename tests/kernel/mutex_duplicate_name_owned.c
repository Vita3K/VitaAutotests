// What a refused mutex leaves in the thread that tried to create it already locked. Thread T, at
// 0xB0, makes an openable mutex named "taken", then tries to make two more openable mutexes with
// that name and an initial count of 1: one with the ceiling 0x80 and one with none. T prints the
// results, its own priority after the refused ceiling mutex, and the results of a lock and an
// unlock of the first mutex. T then ends, and the main thread prints how it ended and deletes the
// first mutex. T's exit status is the first mutex's UID.
//
// On a PS Vita TV on firmware 3.65 both mutexes are refused with 0x80024E02 (DUPLICATE_NAME), T
// stays at 0xB0, the lock and the unlock of the first mutex work, and T ends normally.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define T_PRIORITY 0xB0
#define CEILING 0x80

static int t_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    const SceUID first = sceKernelCreateMutex("taken", SCE_KERNEL_ATTR_OPENABLE, 0, NULL);
    PRINT("create the first mutex", test_created(first));

    SceKernelMutexOptParam opt = { .size = sizeof(opt), .ceilingPriority = CEILING };
    const SceUID ceiling = sceKernelCreateMutex(
        "taken", SCE_KERNEL_ATTR_OPENABLE | SCE_KERNEL_MUTEX_ATTR_CEILING, 1, &opt);
    PRINT("create a locked mutex with a ceiling and the same name", test_created(ceiling));
    PRINT("T's priority after it", sceKernelGetThreadCurrentPriority());

    const SceUID plain = sceKernelCreateMutex("taken", SCE_KERNEL_ATTR_OPENABLE, 1, NULL);
    PRINT("create a locked mutex with no ceiling and the same name", test_created(plain));

    PRINT("lock the first mutex", sceKernelLockMutex(first, 1, NULL));
    PRINT("unlock it", sceKernelUnlockMutex(first, 1));
    if (ceiling >= 0)
        sceKernelDeleteMutex(ceiling);
    if (plain >= 0)
        sceKernelDeleteMutex(plain);
    return first;
}

int main(void) {
    const SceUID t = sceKernelCreateThread("T", t_entry, T_PRIORITY, 0x4000, 0, 0, NULL);
    sceKernelStartThread(t, 0, NULL);
    int status = 0;
    SceUInt32 timeout = TEST_WAIT_US;
    PRINT("wait for T to end", sceKernelWaitThreadEnd(t, &status, &timeout));
    PRINT("T's exit status is a mutex", status > 0);
    if (status > 0)
        PRINT("delete the first mutex", sceKernelDeleteMutex(status));
    sceKernelDeleteThread(t);
    test_exit();
    return 0;
}
