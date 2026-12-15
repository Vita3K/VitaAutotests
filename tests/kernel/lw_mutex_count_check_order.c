// Whether the count check comes before the owner check in the lightweight mutex try lock and
// unlock. It tries bad counts on mutexes in several states, and prints each result and whether the
// first three words of the work area stayed the same.
//
// Cases:
// - a plain mutex that is free: try locks with counts -1 and 0x80000000, unlocks with counts 2 and
//   0x7FFFFFFF
// - a plain mutex that the main thread holds once: try locks with counts 0, -1 and 0x80000000
// - a plain mutex that another thread holds once: try locks with counts 0, -1 and 0x80000000, a try
//   lock with count 1, unlocks with counts 2 and 0x7FFFFFFF, and whether the info names the other
//   thread as owner
// - a recursive mutex in three states: free, held once by the main thread, held once by another
//   thread
// - a work area that was never created: a try lock with count 0
//
// The other thread holds its mutex until the main thread releases it, and every wait has a timeout.
//
// On a PS Vita TV on firmware 3.65 every bad count gives 0x8002000F (ILLEGAL_COUNT) in every state,
// for plain and recursive mutexes, also on a mutex another thread holds, and the work area words
// stay the same each time. A try lock with count 1 on a mutex another thread holds gives 0x80028185
// (LW_MUTEX_FAILED_TO_OWN). A try lock with count 0 on a work area that was never created gives
// 0x80028181 (UNKNOWN_LW_MUTEX_ID).
#include "test.h"
#include "threadmgr_extra.h"

// Counts that a try lock is tried with, and counts that an unlock of a plain mutex is tried with
static const int bad_lock_counts[] = { 0, -1, (int)0x80000000u };
static const char *const bad_lock_names[] = { "0", "-1", "0x80000000" };
static const int bad_unlock_counts[] = { 2, 0x7FFFFFFF };
static const char *const bad_unlock_names[] = { "2", "0x7FFFFFFF" };

// The mutex that the holder thread locks, and the UID of the holder thread
static SceKernelLwMutexWork *held_work;
static SceUID holder_id;
// The holder signals locked once it holds the mutex, and waits on gate before it unlocks
static SceUID locked;
static SceUID gate;

// Copies words 0 to 2 of a work area
static void read_words(const SceKernelLwMutexWork *work, unsigned int *words) {
    const volatile unsigned int *in = (const volatile unsigned int *)work;
    for (unsigned int i = 0; i < 3; i++)
        words[i] = in[i];
}

// Returns 1 when two copies of words 0 to 2 match
static int same_words(const unsigned int *a, const unsigned int *b) {
    for (unsigned int i = 0; i < 3; i++) {
        if (a[i] != b[i])
            return 0;
    }
    return 1;
}

// Locks the mutex, signals locked, waits for gate, then unlocks the mutex
static int holder_thread(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = TEST_WAIT_US;
    sceKernelLockLwMutex(held_work, 1, &timeout);
    holder_id = sceKernelGetThreadId();
    sceKernelSignalSema(locked, 1);
    timeout = 5000000;
    sceKernelWaitSema(gate, 1, &timeout);
    sceKernelUnlockLwMutex(held_work, 1);
    return 0;
}

// Starts the holder on work and returns once it holds the mutex and waits on gate
static SceUID start_holder(SceKernelLwMutexWork *work) {
    held_work = work;
    const SceUID thread = test_start_thread(holder_thread);
    SceUInt32 timeout = TEST_WAIT_US;
    sceKernelWaitSema(locked, 1, &timeout);
    return thread;
}

// Releases the holder, waits at most TEST_WAIT_US for it to end, and deletes it
static void release_holder(SceUID thread) {
    sceKernelSignalSema(gate, 1);
    SceUInt32 timeout = TEST_WAIT_US;
    sceKernelWaitThreadEnd(thread, NULL, &timeout);
    sceKernelDeleteThread(thread);
}

// Tries a lock with each bad count from index first on, and prints each result and whether words 0
// to 2 changed
static void try_bad_counts(SceKernelLwMutexWork *work, const char *state, unsigned int first) {
    for (unsigned int i = first; i < sizeof(bad_lock_counts) / sizeof(bad_lock_counts[0]); i++) {
        unsigned int before[3], after[3];
        read_words(work, before);
        const int result = sceKernelTryLockLwMutex(work, bad_lock_counts[i]);
        read_words(work, after);
        PRINTF(result, "%s: try lock with count %s", state, bad_lock_names[i]);
        PRINTF(same_words(before, after), "%s: words 0 to 2 unchanged after try lock with count %s", state, bad_lock_names[i]);
    }
}

// Unlocks with each bad count for a plain mutex, and prints each result and whether words 0 to 2
// changed
static void unlock_bad_counts(SceKernelLwMutexWork *work, const char *state) {
    for (unsigned int i = 0; i < sizeof(bad_unlock_counts) / sizeof(bad_unlock_counts[0]); i++) {
        unsigned int before[3], after[3];
        read_words(work, before);
        const int result = sceKernelUnlockLwMutex(work, bad_unlock_counts[i]);
        read_words(work, after);
        PRINTF(result, "%s: unlock with count %s", state, bad_unlock_names[i]);
        PRINTF(same_words(before, after), "%s: words 0 to 2 unchanged after unlock with count %s", state, bad_unlock_names[i]);
    }
}

// Prints whether the info of the work area names the holder thread as its owner
static void print_owner_is_holder(SceKernelLwMutexWork *work, const char *state) {
    LwMutexInfo info = { .size = sizeof(info) };
    sceKernelGetLwMutexInfo(work, &info);
    // holder_id stays 0 when the holder thread never ran, so the check fails then
    PRINTF(holder_id != 0 && info.currentOwnerId == holder_id, "%s: info names the holder as owner", state);
}

int main(void) {
    static SceKernelLwMutexWork work;
    SceUInt32 timeout;
    locked = sceKernelCreateSema("locked", 0, 0, 1, NULL);
    gate = sceKernelCreateSema("gate", 0, 0, 1, NULL);

    // A plain mutex that is free. Count 0 on a free mutex is covered by sema_mutex_edges.
    sceKernelCreateLwMutex(&work, "plain", 0, 0, NULL);
    try_bad_counts(&work, "plain mutex free", 1);
    unlock_bad_counts(&work, "plain mutex free");
    sceKernelDeleteLwMutex(&work);

    // A plain mutex that the main thread holds once
    sceKernelCreateLwMutex(&work, "plain", 0, 0, NULL);
    timeout = TEST_WAIT_US;
    PRINT("plain mutex held by main: lock with count 1", sceKernelLockLwMutex(&work, 1, &timeout));
    try_bad_counts(&work, "plain mutex held by main", 0);
    sceKernelUnlockLwMutex(&work, 1);
    sceKernelDeleteLwMutex(&work);

    // A plain mutex that another thread holds once. The bad counts and the control with count 1 are
    // tried while the other thread owns the mutex.
    sceKernelCreateLwMutex(&work, "plain", 0, 0, NULL);
    const SceUID plain_holder = start_holder(&work);
    try_bad_counts(&work, "plain mutex held by another thread", 0);
    PRINT("plain mutex held by another thread: try lock with count 1", sceKernelTryLockLwMutex(&work, 1));
    unlock_bad_counts(&work, "plain mutex held by another thread");
    print_owner_is_holder(&work, "plain mutex held by another thread");
    release_holder(plain_holder);
    sceKernelDeleteLwMutex(&work);

    // A recursive mutex that is free
    sceKernelCreateLwMutex(&work, "recursive", LW_MUTEX_ATTR_RECURSIVE, 0, NULL);
    try_bad_counts(&work, "recursive mutex free", 0);
    sceKernelDeleteLwMutex(&work);

    // A recursive mutex that the main thread holds once
    sceKernelCreateLwMutex(&work, "recursive", LW_MUTEX_ATTR_RECURSIVE, 0, NULL);
    timeout = TEST_WAIT_US;
    PRINT("recursive mutex held by main: lock with count 1", sceKernelLockLwMutex(&work, 1, &timeout));
    try_bad_counts(&work, "recursive mutex held by main", 0);
    sceKernelUnlockLwMutex(&work, 1);
    sceKernelDeleteLwMutex(&work);

    // A recursive mutex that another thread holds once
    sceKernelCreateLwMutex(&work, "recursive", LW_MUTEX_ATTR_RECURSIVE, 0, NULL);
    const SceUID recursive_holder = start_holder(&work);
    try_bad_counts(&work, "recursive mutex held by another thread", 0);
    release_holder(recursive_holder);
    sceKernelDeleteLwMutex(&work);

    sceKernelDeleteSema(locked);
    sceKernelDeleteSema(gate);

    // A work area that was never created. Last, so an implementation that fails on it loses nothing.
    static SceKernelLwMutexWork zeroed;
    PRINT("try lock with count 0 on a work area never created", sceKernelTryLockLwMutex(&zeroed, 0));

    test_exit();
    return 0;
}
