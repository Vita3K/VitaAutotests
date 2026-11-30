// The wait count in word 1 of a lightweight mutex's work area and the other words in three more
// situations than lw_wait_count_words_more shows. The cases:
// - a lock of a count of 2 on a mutex without the recursive attribute, held by the main thread,
//   with a timeout. lw_mutex_semantics shows the result, this case prints the words after it
// - three waiters A, B and C at the priorities 0xB4, 0xA8 and 0xBC queue for a held mutex in that
//   order, once on a mutex with no attributes and once on one with SCE_KERNEL_ATTR_THREAD_PRIO.
//   The main thread unlocks, and each holder waits at a gate and unlocks in turn. The test prints
//   which waiter got the mutex in each turn and the words while it holds the mutex
// - a thread W waits for a mutex that the main thread holds, and the main thread deletes the
//   mutex. The test prints the words after the delete, W's result, then creates a mutex in the
//   same work area and prints the words after the create, after a lock and after the unlock
//
// The main thread runs at 0x60 and the waiters at 0xB0 or below, all on core 0, so a waiter only
// runs while the main thread waits. Every waiter waits at most 6 s.
//
// On a PS Vita TV on firmware 3.65 the lock of a count of 2 fails with 0x8002000F before the
// mutex is looked at, so word 1 stays 0 and the main thread still owns the mutex once. A unlock
// that hands the mutex to a waiter writes the number of the waiters left in word 1, so for three
// waiters it is 2, then 1, then 0, and word 2 is the count the waiter asked for. The waiters get
// the mutex in the order A, B, C without the attribute and B, A, C with it. The delete leaves words
// 0 to 2 as they were, with word 1 at the 1 W raised, and W's lock gives 0x80028006. The create in
// the same work area writes all three words again, so they are 0, 0 and 0 and a lock and unlock
// work from them.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
#define WAITERS 3
#define LOCK_TIMEOUT (3 * TEST_WAIT_US)

static SceKernelLwMutexWork mutex;
static SceUID gate, mutex_uid;
static volatile int want[WAITERS], lock_result[WAITERS], unlock_result[WAITERS];
static volatile int turns, turn_slot[WAITERS];

static unsigned int word(int i) {
    return ((const volatile unsigned int *)&mutex)[i];
}

static SceUInt32 waiters(void) {
    LwMutexInfo info = { .size = sizeof(info) };
    sceKernelGetLwMutexInfo(&mutex, &info);
    return info.numWaitThreads;
}

// Prints the first three words of the work area, with word 0 compared to owner
static void print_three_words(const char *step, SceUID owner) {
    PRINTF(word(0) == (unsigned int)owner, "%s: word 0 is the expected owner", step);
    PRINTF(word(1), "%s: word 1", step);
    PRINTF(word(2), "%s: word 2", step);
}

// Prints the words of the work area and the waiter count
static void print_words(const char *step, SceUID owner) {
    print_three_words(step, owner);
    PRINTF(waiters(), "%s: the waiters", step);
}

static void create(SceUInt32 attr) {
    sceKernelCreateLwMutex(&mutex, "mutex", attr, 0, NULL);
    LwMutexInfo info = { .size = sizeof(info) };
    sceKernelGetLwMutexInfo(&mutex, &info);
    mutex_uid = info.uid;
}

// Locks the mutex with the count of its slot, holds it at the gate, then unlocks it
static int holder_entry(SceSize args, void *argp) {
    (void)args;
    const int slot = *(const int *)argp;
    SceUInt32 timeout = LOCK_TIMEOUT;
    lock_result[slot] = sceKernelLockLwMutex(&mutex, want[slot], &timeout);
    if (lock_result[slot] == 0) {
        turn_slot[turns] = slot;
        turns++;
        timeout = LOCK_TIMEOUT;
        sceKernelWaitSema(gate, 1, &timeout);
        unlock_result[slot] = sceKernelUnlockLwMutex(&mutex, want[slot]);
    }
    return 0;
}

static SceUID start_holder(int slot, int count, int priority) {
    want[slot] = count;
    lock_result[slot] = unlock_result[slot] = 0xDEAD;
    const SceUID thread = sceKernelCreateThread("holder", holder_entry, priority, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(thread, sizeof(slot), &slot);
    return thread;
}

// The waiters get the mutex in an order that depends on the attribute
static void run_queue(const char *name, SceUInt32 attr) {
    static const int priorities[WAITERS] = { 0xB4, 0xA8, 0xBC };
    SceUID threads[WAITERS];
    const SceUID main_thread = sceKernelGetThreadId();
    create(attr);
    gate = sceKernelCreateSema("gate", 0, 0, 1, NULL);
    turns = 0;
    sceKernelLockLwMutex(&mutex, 1, NULL);
    for (int i = 0; i < WAITERS; i++) {
        threads[i] = start_holder(i, 1, priorities[i]);
        TEST_WAIT_FOR(test_in_wait(threads[i], WAIT_TYPE_LW_MUTEX, mutex_uid));
    }
    char step[96];
    sceClibSnprintf(step, sizeof(step), "%s: queued", name);
    print_words(step, main_thread);
    PRINTF(sceKernelUnlockLwMutex(&mutex, 1), "%s: the main thread's unlock", name);
    for (int turn = 0; turn < WAITERS; turn++) {
        TEST_WAIT_FOR(turns == turn + 1);
        const int slot = turn_slot[turn];
        PRINTF(slot, "%s: the waiter in turn %d", name, turn + 1);
        sceClibSnprintf(step, sizeof(step), "%s: turn %d", name, turn + 1);
        print_words(step, threads[slot]);
        sceKernelSignalSema(gate, 1);
    }
    for (int i = 0; i < WAITERS; i++) {
        test_join_thread(threads[i]);
        PRINTF(lock_result[i], "%s: the lock of waiter %d", name, i);
        PRINTF(unlock_result[i], "%s: the unlock of waiter %d", name, i);
    }
    sceClibSnprintf(step, sizeof(step), "%s: after the last unlock", name);
    print_words(step, 0);
    sceKernelDeleteSema(gate);
    sceKernelDeleteLwMutex(&mutex);
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);
    const SceUID main_thread = sceKernelGetThreadId();

    // A lock of a count of 2 that the mutex refuses
    create(0);
    sceKernelLockLwMutex(&mutex, 1, NULL);
    test_join_thread(start_holder(0, 2, WAITER_PRIORITY));
    PRINT("count of 2 on a plain mutex: the lock", lock_result[0]);
    print_words("count of 2 on a plain mutex: after it", main_thread);
    sceKernelUnlockLwMutex(&mutex, 1);
    sceKernelDeleteLwMutex(&mutex);

    run_queue("no attributes", 0);
    run_queue("priority queue", SCE_KERNEL_ATTR_THREAD_PRIO);

    // The delete with a waiter, then a create in the same work area
    create(0);
    gate = sceKernelCreateSema("gate", 0, 0, 1, NULL);
    sceKernelLockLwMutex(&mutex, 1, NULL);
    // A lock that wrongly works records its turn, so it starts from slot 0 again
    turns = 0;
    const SceUID w = start_holder(0, 1, WAITER_PRIORITY);
    TEST_WAIT_FOR(test_in_wait(w, WAIT_TYPE_LW_MUTEX, mutex_uid));
    print_words("delete with a waiter: W queued", main_thread);
    PRINT("delete with a waiter: the delete", sceKernelDeleteLwMutex(&mutex));
    print_three_words("delete with a waiter: after the delete", main_thread);
    test_join_thread(w);
    PRINT("delete with a waiter: W's lock", lock_result[0]);
    PRINT("delete with a waiter: the create in the same work area", sceKernelCreateLwMutex(&mutex, "again", 0, 0, NULL));
    print_words("delete with a waiter: after the create", 0);
    PRINT("delete with a waiter: the main thread's lock", sceKernelLockLwMutex(&mutex, 1, NULL));
    print_words("delete with a waiter: after the lock", main_thread);
    PRINT("delete with a waiter: the main thread's unlock", sceKernelUnlockLwMutex(&mutex, 1));
    print_words("delete with a waiter: after the unlock", 0);
    PRINT("delete with a waiter: the last delete", sceKernelDeleteLwMutex(&mutex));
    sceKernelDeleteSema(gate);

    test_exit();
    return 0;
}
