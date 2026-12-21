// sceKernelSignalCondTo with a UID that isn't a condition variable, together with a thread argument
// that is 0 or a thread that doesn't exist. The error shows which check runs first. Cases: an
// unknown UID and thread 0, a deleted condition variable and thread 0, a semaphore and thread 0, an
// unknown UID and an unknown thread, and a semaphore and an unknown thread. Nothing waits, and no
// other thread is made.
//
// On a PS Vita TV on firmware 3.65 every case with thread 0 gives 0x80028022 (ILLEGAL_THREAD_ID),
// so thread 0 is refused before the condition variable is looked up. An unknown UID with an unknown
// thread gives 0x800281A1 (UNKNOWN_COND_ID), and a semaphore with an unknown thread gives
// 0x80028021 (UNKNOWN_THREAD_ID).
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

int main(void) {
    const SceUID mutex = sceKernelCreateMutex("m", 0, 0, NULL);
    PRINT("create the mutex", test_created(mutex));
    const SceUID cond = sceKernelCreateCond("c", 0, mutex, NULL);
    PRINT("create the condition variable", test_created(cond));
    const SceUID deleted = sceKernelCreateCond("d", 0, mutex, NULL);
    PRINT("create a condition variable to delete", test_created(deleted));
    sceKernelDeleteCond(deleted);
    const SceUID sema = sceKernelCreateSema("s", 0, 0, 1, NULL);
    PRINT("create the semaphore", test_created(sema));

    PRINT("unknown condition variable and thread 0", sceKernelSignalCondTo(0x12345, 0));
    PRINT("deleted condition variable and thread 0", sceKernelSignalCondTo(deleted, 0));
    PRINT("semaphore and thread 0", sceKernelSignalCondTo(sema, 0));
    PRINT("unknown condition variable and unknown thread", sceKernelSignalCondTo(0x12345, 0x12345));
    PRINT("semaphore and unknown thread", sceKernelSignalCondTo(sema, 0x12345));

    // Cleanup, printed as 1 for each delete that failed
    PRINT("delete the condition variable failed", sceKernelDeleteCond(cond) < 0);
    PRINT("delete the semaphore failed", sceKernelDeleteSema(sema) < 0);
    PRINT("delete the mutex failed", sceKernelDeleteMutex(mutex) < 0);

    test_exit();
    return 0;
}
