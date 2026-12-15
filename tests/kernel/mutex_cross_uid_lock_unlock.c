// Locks and unlocks a recursive openable mutex through its two UIDs, the creating UID and the
// opened UID, and reads the lock count, the owner and the UID each info call reports after each
// step. The cases: lock through the opened UID and then through the creating UID, the state
// through each UID, unlock through the creating UID and then through the opened UID, the state
// through each UID after each, and last an unlock through each UID after the opened UID unlock.
// Then closing the opened UID and deleting the creating one.
//
// A reported UID prints 0 for the UID the info call was made through, 1 for the other UID,
// and 2 for anything else. The owner prints 0 for the calling thread, 1 when no thread owns
// the mutex, and 2 for another thread.
//
// On a PS Vita TV on firmware 3.65 both UIDs show the same count and the same owner. Create,
// open, the two locks, the two unlocks, the close and the delete all return 0. After two locks
// the count is 2 and the owner is the calling thread. After the unlock through the creating UID
// the count is 1 and the owner is still the calling thread. After the unlock through the opened
// UID the count is 0 and no thread owns the mutex. Each info call returns 0 and reports the UID
// it was called through. The unlock with no lock held returns 0x80028146 (MUTEX_NOT_OWNED)
// through both UIDs.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define NAME "Crossed"

// 0 for given, 1 for other, 2 for anything else
static int which(SceUID seen, SceUID given, SceUID other) {
    return seen == given ? 0 : seen == other ? 1 : 2;
}

// 0 for the calling thread, 1 for no owner, 2 for another thread
static int owner_of(SceUID owner, SceUID me) {
    return owner == me ? 0 : owner == 0 ? 1 : 2;
}

// Reads the info of the mutex through uid and returns the result of the info call
static int get_info(SceUID uid, MutexInfo *info) {
    *info = (MutexInfo){ .size = sizeof(*info) };
    return sceKernelGetMutexInfo(uid, (SceKernelMutexInfo *)info);
}

// Prints the info through uid: its result, the UID it reports, the count and the owner
static void print_state(const char *step, const char *via, SceUID uid, SceUID other, SceUID me) {
    MutexInfo info;
    const int result = get_info(uid, &info);
    PRINTF(result, "%s: info through the %s", step, via);
    PRINTF(which(info.mutexId, uid, other), "%s: the UID the info through the %s reports", step, via);
    PRINTF(info.currentCount, "%s: the count through the %s", step, via);
    PRINTF(owner_of(info.currentOwnerId, me), "%s: the owner through the %s", step, via);
}

int main(void) {
    const SceUID creating = sceKernelCreateMutex(NAME, SCE_KERNEL_ATTR_OPENABLE | SCE_KERNEL_MUTEX_ATTR_RECURSIVE, 0, NULL);
    const SceUID opened = sceKernelOpenMutex(NAME);
    PRINT("create the mutex", test_created(creating));
    PRINT("open the mutex by its name", test_created(opened));
    const SceUID me = sceKernelGetThreadId();

    SceUInt32 timeout = 1000000;
    PRINT("lock: through the opened UID", sceKernelLockMutex(opened, 1, &timeout));
    timeout = 1000000;
    PRINT("lock: through the creating UID", sceKernelLockMutex(creating, 1, &timeout));
    print_state("after two locks", "creating UID", creating, opened, me);
    print_state("after two locks", "opened UID", opened, creating, me);

    PRINT("unlock: through the creating UID", sceKernelUnlockMutex(creating, 1));
    print_state("after the creating UID unlock", "creating UID", creating, opened, me);
    print_state("after the creating UID unlock", "opened UID", opened, creating, me);

    PRINT("unlock: through the opened UID", sceKernelUnlockMutex(opened, 1));
    print_state("after the opened UID unlock", "creating UID", creating, opened, me);
    print_state("after the opened UID unlock", "opened UID", opened, creating, me);

    PRINT("unlock with no lock held: through the creating UID", sceKernelUnlockMutex(creating, 1));
    PRINT("unlock with no lock held: through the opened UID", sceKernelUnlockMutex(opened, 1));

    // Each object is closed or deleted only if its create or open call gave a UID
    if (opened >= 0)
        PRINT("close the opened UID", sceKernelCloseMutex(opened));
    if (creating >= 0)
        PRINT("delete the creating UID", sceKernelDeleteMutex(creating));
    test_exit();
    return 0;
}
