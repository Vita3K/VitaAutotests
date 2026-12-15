// A mutex whose owner thread ends while holding it. Its creating UID is deleted, so the opened
// UID is the only one left. The main thread makes an openable mutex, opens it by its name and
// deletes the creating UID. An owner thread locks the mutex through the opened UID, waits until
// the main thread is in a wait for the mutex or for about a second, and returns without unlocking
// it. The main thread locks the mutex through the opened UID with a timeout of 2 seconds, then
// reads the mutex through that UID, unlocks it and closes it. The cases are, in order:
// - create the openable mutex, open it by its name, and delete the creating UID
// - the owner's lock through the opened UID
// - the main thread's lock through the opened UID
// - the info through the opened UID, its lock count, and whether the main thread is its owner
// - the unlock and the close through the opened UID
//
// On a PS Vita TV on firmware 3.65 every call returns 0. The owner locks the mutex through the
// opened UID, and once it has ended the main thread's lock through the opened UID works. The info
// call through that UID then reads a count of 1 with the main thread as the owner.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define NAME "Owner exit opened mutex"

static SceUID main_thread;
static SceUID opened_uid;
static volatile int owner_lock_result = 0xDEAD;
static volatile int owner_locked;

// Returns once thread is in a wait for a mutex, or after about a second
static void wait_for_mutex_wait(SceUID thread) {
    for (int i = 0; i < 1000; i++) {
        SceKernelThreadInfo info = { .size = sizeof(info) };
        if (sceKernelGetThreadInfo(thread, &info) == 0 && info.waitType == WAIT_TYPE_MUTEX)
            return;
        sceKernelDelayThread(1000);
    }
}

// Locks the mutex through the opened UID, then ends once the main thread waits for the lock
static int owner_thread(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt timeout = TEST_WAIT_US;
    owner_lock_result = sceKernelLockMutex(opened_uid, 1, &timeout);
    owner_locked = 1;
    wait_for_mutex_wait(main_thread);
    return 0;
}

int main(void) {
    main_thread = sceKernelGetThreadId();

    const SceUID creating = sceKernelCreateMutex(NAME, SCE_KERNEL_ATTR_OPENABLE, 0, NULL);
    PRINT("create the openable mutex", test_created(creating));
    opened_uid = sceKernelOpenMutex(NAME);
    PRINT("open the mutex by its name", test_created(opened_uid));
    PRINT("delete the creating UID", sceKernelDeleteMutex(creating));

    const SceUID owner = test_start_thread(owner_thread);
    TEST_WAIT_FOR(owner_locked);

    SceUInt32 timeout = TEST_WAIT_US;
    const int lock_result = sceKernelLockMutex(opened_uid, 1, &timeout);

    test_join_thread(owner);
    PRINT("the owner's lock through the opened UID", owner_lock_result);

    MutexInfo info = { .size = sizeof(info) };
    const int info_result = sceKernelGetMutexInfo(opened_uid, (SceKernelMutexInfo *)&info);
    PRINT("the main thread's lock through the opened UID", lock_result);
    PRINT("the info through the opened UID", info_result);
    PRINT("the count of the mutex after the lock", info.currentCount);
    PRINT("the main thread is the owner after the lock", info.currentOwnerId == sceKernelGetThreadId());

    PRINT("unlock the mutex through the opened UID", sceKernelUnlockMutex(opened_uid, 1));
    PRINT("close the opened UID", sceKernelCloseMutex(opened_uid));

    test_exit();
    return 0;
}
