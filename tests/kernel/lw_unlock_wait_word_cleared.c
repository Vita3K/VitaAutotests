// An unlock of a lightweight mutex after its wait count word was set to 0 while a thread waits.
// The main thread locks the mutex, a thread W waits to lock it with a 1 s timeout, and the main
// thread writes 0 to word 1 and unlocks. The test prints the unlock's result, whether W still waits,
// the info's waiter count and the words, then a try lock and an unlock of the main thread, and W's
// result once it ends.
//
// On a PS Vita TV on firmware 3.65 the unlock gives 0 and clears words 0 to 2 without handing the
// mutex to W, which still waits, and the info still counts it. The try lock gives 0 and writes the
// main thread to word 0, the unlock after it gives 0 and W still waits. W times out with 0x80028005,
// and words 0 and 1 are 0 at the end.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

static SceKernelLwMutexWork mutex;
static volatile int waiter_result = 0xDEAD;

static volatile unsigned int *words(void) { return (volatile unsigned int *)&mutex; }

// Waits for the mutex for at most 1 s, and unlocks it if that worked
static int waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = 1000000;
    waiter_result = sceKernelLockLwMutex(&mutex, 1, &timeout);
    if (waiter_result == 0)
        sceKernelUnlockLwMutex(&mutex, 1);
    return 0;
}

static SceUInt32 wait_type_of(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    sceKernelGetThreadInfo(thread, &info);
    return info.waitType;
}

int main(void) {
    const SceUID main_thread = sceKernelGetThreadId();
    sceKernelCreateLwMutex(&mutex, "lw", 0, 0, NULL);
    SceUInt32 timeout = TEST_WAIT_US;
    PRINT("lock", sceKernelLockLwMutex(&mutex, 1, &timeout));
    const SceUID w = test_start_thread(waiter);
    TEST_WAIT_FOR(wait_type_of(w) == WAIT_TYPE_LW_MUTEX);
    PRINT("word 1 while W waits", words()[1]);

    words()[1] = 0;
    PRINT("the unlock", sceKernelUnlockLwMutex(&mutex, 1));
    PRINT("W still waits", wait_type_of(w) == WAIT_TYPE_LW_MUTEX);
    LwMutexInfo info = { .size = sizeof(info) };
    sceKernelGetLwMutexInfo(&mutex, &info);
    PRINT("info waiters", info.numWaitThreads);
    PRINT("word 0 after the unlock", words()[0]);
    PRINT("word 1 after the unlock", words()[1]);
    PRINT("word 2 after the unlock", words()[2]);

    PRINT("the main thread's try lock", sceKernelTryLockLwMutex(&mutex, 1));
    PRINT("word 0 is the main thread", words()[0] == (unsigned int)main_thread);
    PRINT("the main thread's unlock", sceKernelUnlockLwMutex(&mutex, 1));
    PRINT("W still waits after it", wait_type_of(w) == WAIT_TYPE_LW_MUTEX);

    test_join_thread(w);
    PRINT("W's lock", waiter_result);
    PRINT("word 0 at the end", words()[0]);
    PRINT("word 1 at the end", words()[1]);

    sceKernelDeleteLwMutex(&mutex);
    test_exit();
    return 0;
}
