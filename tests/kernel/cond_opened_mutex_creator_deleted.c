// A condition variable made with the opened UID of an openable mutex, after the mutex's creating
// UID is deleted while the opened UID stays open. The test makes the mutex and opens it, then
// makes a condition variable with the opened UID. It prints the condition's info and the mutex
// UID it reports, deletes the creating UID, and prints both again. Then it locks the mutex through
// the opened UID, waits on the condition for 1 ms with nothing to signal it, unlocks, signals the
// condition, and deletes the condition and closes the opened UID. The UID an info call reports
// prints 0 for the opened UID, 1 for the creating UID and 2 for anything else. The cases are:
// - the condition's info before the delete, and the mutex UID it reports
// - the delete of the creating UID while the opened UID is still open
// - the condition's info after the delete, and the mutex UID it reports
// - the lock of the mutex through the opened UID
// - a timed wait on the condition with the mutex locked through the opened UID
// - the unlock through the opened UID, and a signal of the condition after the delete
// - the delete of the condition, and the close of the opened UID
//
// On a PS Vita TV on firmware 3.65 the info call reports the creating UID as the mutex UID both
// before and after the delete of the creating UID. The timed wait returns 0x80028005
// (WAIT_TIMEOUT). Every other call returns 0, including the delete of the creating UID, the lock
// and unlock through the opened UID, the signal after the delete, and the deletes and closes.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

// 0 for given, 1 for other, 2 for anything else
static int which(SceUID seen, SceUID given, SceUID other) {
    return seen == given ? 0 : seen == other ? 1 : 2;
}

// Returns the info result, and stores the mutex UID the info reports in seen
static int cond_info(SceUID cond, SceUID *seen) {
    SceKernelCondInfo info = { .size = sizeof(info) };
    const int result = sceKernelGetCondInfo(cond, &info);
    *seen = info.mutexId;
    return result;
}

int main(void) {
    const SceUID mutex = sceKernelCreateMutex("Cond mutex", SCE_KERNEL_ATTR_OPENABLE, 0, NULL);
    const SceUID opened = sceKernelOpenMutex("Cond mutex");
    PRINT("create the openable mutex", test_created(mutex));
    PRINT("open the mutex", test_created(opened));
    const SceUID cond = sceKernelCreateCond("cond", 0, opened, NULL);
    PRINT("create the condition variable with the opened UID", test_created(cond));

    SceUID seen = 0;
    int result = cond_info(cond, &seen);
    PRINT("info before the delete: the result", result);
    PRINT("info before the delete: the mutex UID it reports", which(seen, opened, mutex));

    PRINT("delete the creating UID while the opened UID stays open", sceKernelDeleteMutex(mutex));
    result = cond_info(cond, &seen);
    PRINT("info after the delete: the result", result);
    PRINT("info after the delete: the mutex UID it reports", which(seen, opened, mutex));

    SceUInt timeout = TEST_WAIT_US;
    PRINT("lock the mutex through the opened UID", sceKernelLockMutex(opened, 1, &timeout));
    timeout = 1000;
    PRINT("timed wait with the mutex locked through the opened UID",
        sceKernelWaitCond(cond, &timeout));
    PRINT("unlock the mutex through the opened UID", sceKernelUnlockMutex(opened, 1));
    PRINT("signal the condition after the delete", sceKernelSignalCond(cond));

    PRINT("delete the condition", sceKernelDeleteCond(cond));
    PRINT("close the opened UID", sceKernelCloseMutex(opened));
    test_exit();
    return 0;
}
