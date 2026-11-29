// What a lightweight mutex created after another one was deleted shows of the deleted one. A thread
// W waits on a lightweight condition variable, the main thread holds the mutex, signals the
// condition and deletes the mutex before W runs, so W is left waiting to lock a mutex that is gone.
// cond_delete_relock shows that W doesn't return from the wait within 5 s then. The main thread
// then creates a second mutex in a fresh work area, locks it and unlocks it, and the test prints
// the second mutex's words and waiter count, whether W's wait returned within 5 s and what it
// returned with. The deleted mutex's kernel object goes back to a pool, so the question is whether
// the next create gets the same object, with W still on its queue.
//
// The main thread runs at 0x60 and W at 0xB0, both on core 0, so W only runs while the main thread
// waits. W's wait has a timeout of 6 s.
//
// On a PS Vita TV on firmware 3.65 the second mutex works like any new one, the lock and the
// unlock of the main thread give 0 and leave the words at 0, with no waiter. W's wait returns 0
// within 5 s without the mutex, so its unlock fails with 0x80028186.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0

static SceKernelLwMutexWork mutex, second;
static SceKernelLwCondWork cond;
static SceUID cond_uid;
static volatile int wait_result = 0xDEAD, unlock_result = 0xDEAD, done;

// Locks the mutex, waits on the condition, then unlocks the mutex
static int waiter_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    sceKernelLockLwMutex(&mutex, 1, NULL);
    SceUInt32 timeout = 3 * TEST_WAIT_US;
    wait_result = sceKernelWaitLwCond(&cond, &timeout);
    unlock_result = sceKernelUnlockLwMutex(&mutex, 1);
    done = 1;
    return 0;
}

static unsigned int word(const SceKernelLwMutexWork *work, int i) {
    return ((const volatile unsigned int *)work)[i];
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);

    sceKernelCreateLwMutex(&mutex, "mutex", 0, 0, NULL);
    sceKernelCreateLwCond(&cond, "cond", 0, &mutex, NULL);
    LwCondInfo cond_info = { .size = sizeof(cond_info) };
    sceKernelGetLwCondInfo(&cond, &cond_info);
    cond_uid = cond_info.uid;
    const SceUID w = sceKernelCreateThread("waiter", waiter_entry, WAITER_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(w, 0, NULL);
    TEST_WAIT_FOR(test_in_wait(w, WAIT_TYPE_LW_COND, cond_uid));
    PRINT("W waits on the condition", test_in_wait(w, WAIT_TYPE_LW_COND, cond_uid));

    // The signal, the delete and the second mutex come before W runs again. Printing waits, which
    // lets W run, so the results are printed after the calls.
    sceKernelLockLwMutex(&mutex, 1, NULL);
    const int signal_result = sceKernelSignalLwCond(&cond);
    const int delete_result = sceKernelDeleteLwMutex(&mutex);
    const int still_waiting = wait_result == 0xDEAD;
    const int create_result = sceKernelCreateLwMutex(&second, "second", 0, 0, NULL);
    const int lock_result = sceKernelLockLwMutex(&second, 1, NULL);
    const int unlock = sceKernelUnlockLwMutex(&second, 1);
    LwMutexInfo info = { .size = sizeof(info) };
    const int info_result = sceKernelGetLwMutexInfo(&second, &info);
    const unsigned int words[3] = { word(&second, 0), word(&second, 1), word(&second, 2) };
    PRINT("signal", signal_result);
    PRINT("delete the mutex", delete_result);
    PRINT("W is still in its wait", still_waiting);
    PRINT("create the second mutex", create_result);
    PRINT("second mutex: lock", lock_result);
    PRINT("second mutex: unlock", unlock);
    PRINT("second mutex: info", info_result);
    PRINT("second mutex: word 0 is 0", words[0] == 0);
    PRINT("second mutex: word 0 is W", words[0] == (unsigned int)w);
    PRINT("second mutex: word 1", words[1]);
    PRINT("second mutex: word 2", words[2]);
    PRINT("second mutex: the waiters", info.numWaitThreads);

    TEST_WAIT_FOR(done);
    PRINT("W's wait returned within 5 s", done);
    if (done) {
        PRINT("W's wait", wait_result);
        PRINT("W's unlock", unlock_result);
        sceKernelWaitThreadEnd(w, NULL, NULL);
        sceKernelDeleteThread(w);
    }
    PRINT("delete the second mutex", sceKernelDeleteLwMutex(&second));
    PRINT("delete the condition", sceKernelDeleteLwCond(&cond));

    test_exit();
    return 0;
}
