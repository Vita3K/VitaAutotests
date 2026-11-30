// Deleting a lightweight condition variable while it has two groups of waiters. Waiter A waits on
// the condition, then the main thread holds the mutex and signals the condition once, so A leaves
// the condition's queue and waits to lock the mutex again. Waiter B was queued behind A on the
// condition and is still there. The main thread then deletes the condition and unlocks the mutex.
// delete_with_waiters only has waiters that no signal moved. Printed:
// - the wait type A and B report before the delete
// - the delete's result
// - the result of each waiter's wait and of its unlock of the mutex afterwards
// - the main thread's unlock, and whether the mutex can be locked again afterwards
//
// On a PS Vita TV on firmware 3.65 A reports 0x400000 and B 0x200000 before the delete. A, the
// signaled one that waited for the mutex, gets 0 with the mutex and its unlock gives 0. The delete
// ends B's wait on the condition with 0x800281C3 and B's unlock fails with 0x80028186. The main
// thread's unlock works and it locks the mutex again after.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

static SceKernelLwMutexWork lw_mutex;
static SceKernelLwCondWork lw_cond;
static volatile int wait_result[2], unlock_result[2];

// Locks the mutex, waits on the condition and unlocks the mutex whatever the wait returned
static int waiter(SceSize args, void *argp) {
    (void)args;
    const int i = *(const int *)argp;
    sceKernelLockLwMutex(&lw_mutex, 1, NULL);
    SceUInt timeout = 2 * TEST_WAIT_US;
    wait_result[i] = sceKernelWaitLwCond(&lw_cond, &timeout);
    unlock_result[i] = sceKernelUnlockLwMutex(&lw_mutex, 1);
    return 0;
}

static SceUInt32 wait_type(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    if (sceKernelGetThreadInfo(thread, &info) < 0)
        return 0;
    return info.waitType & ~WAIT_TYPE_CB;
}

int main(void) {
    sceKernelCreateLwMutex(&lw_mutex, "mutex", 0, 0, NULL);
    sceKernelCreateLwCond(&lw_cond, "cond", 0, &lw_mutex, NULL);
    wait_result[0] = wait_result[1] = unlock_result[0] = unlock_result[1] = 0xDEAD;

    // A queues on the condition first, then B behind it
    SceUID threads[2];
    for (int i = 0; i < 2; i++) {
        threads[i] = test_start_thread_arg(waiter, i);
        TEST_WAIT_FOR(wait_type(threads[i]) == WAIT_TYPE_LW_COND);
    }

    // The signal moves A to the mutex, which the main thread holds
    sceKernelLockLwMutex(&lw_mutex, 1, NULL);
    PRINT("signal the condition once", sceKernelSignalLwCond(&lw_cond));
    TEST_WAIT_FOR(wait_type(threads[0]) == WAIT_TYPE_LW_COND_MUTEX);
    PRINT("A waits for the mutex", wait_type(threads[0]));
    PRINT("B waits on the condition", wait_type(threads[1]));

    PRINT("delete the condition", sceKernelDeleteLwCond(&lw_cond));
    PRINT("main unlocks the mutex", sceKernelUnlockLwMutex(&lw_mutex, 1));
    for (int i = 0; i < 2; i++)
        test_join_thread(threads[i]);
    PRINT("A's wait", wait_result[0]);
    PRINT("A's unlock of the mutex", unlock_result[0]);
    PRINT("B's wait", wait_result[1]);
    PRINT("B's unlock of the mutex", unlock_result[1]);

    PRINT("main locks the mutex again", sceKernelTryLockLwMutex(&lw_mutex, 1));
    PRINT("main unlocks it", sceKernelUnlockLwMutex(&lw_mutex, 1));

    sceKernelDeleteLwMutex(&lw_mutex);
    test_exit();
    return 0;
}
