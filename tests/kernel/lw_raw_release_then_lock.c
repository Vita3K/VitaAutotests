// A lightweight mutex let go by writing its work area while it is held, and then a lock of
// another thread. The main thread locks the mutex and writes 0 to words 0 and 2. A thread T locks
// with a 200 ms timeout and unlocks, and the test prints T's results and whether word 0 named T
// while T held it. Then the main thread unlocks and the test prints the info.
//
// On a PS Vita TV on firmware 3.65 T's lock gives 0 at once, word 0 names T while T holds the mutex
// and T's unlock gives 0. The main thread's unlock then gives 0x80028186, since word 0 no longer
// names it, and the info reports no owner and a count of 0.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

static SceKernelLwMutexWork mutex;
static volatile int lock_result = 0xDEAD, unlock_result = 0xDEAD, owner_was_t = 0xDEAD;

static volatile unsigned int *words(void) { return (volatile unsigned int *)&mutex; }

// Locks the mutex for at most 200 ms, checks word 0, and unlocks it if the lock worked
static int locker(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = 200000;
    lock_result = sceKernelLockLwMutex(&mutex, 1, &timeout);
    if (lock_result == 0) {
        owner_was_t = words()[0] == (unsigned int)sceKernelGetThreadId();
        unlock_result = sceKernelUnlockLwMutex(&mutex, 1);
    }
    return 0;
}

int main(void) {
    sceKernelCreateLwMutex(&mutex, "lw", 0, 0, NULL);
    SceUInt32 timeout = TEST_WAIT_US;
    PRINT("lock", sceKernelLockLwMutex(&mutex, 1, &timeout));
    words()[0] = 0;
    words()[2] = 0;

    const SceUID t = test_start_thread(locker);
    test_join_thread(t);
    PRINT("T's lock", lock_result);
    PRINT("word 0 named T while it held the mutex", owner_was_t);
    PRINT("T's unlock", unlock_result);

    PRINT("the main thread's unlock", sceKernelUnlockLwMutex(&mutex, 1));
    LwMutexInfo info = { .size = sizeof(info) };
    PRINT("info", sceKernelGetLwMutexInfo(&mutex, &info));
    PRINT("info owner", info.currentOwnerId);
    PRINT("info count", info.currentCount);
    PRINT("word 0 at the end", words()[0]);

    sceKernelDeleteLwMutex(&mutex);
    test_exit();
    return 0;
}
