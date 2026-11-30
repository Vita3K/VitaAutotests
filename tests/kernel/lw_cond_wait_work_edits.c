// What a lightweight condition variable wait does with the work area of its lightweight mutex when
// the program has changed the words, and where the words go when threads queue for the mutex.
// The kernel unlocks the mutex for the wait with the work area the mutex was created with, which
// the wait takes from the condition variable and not from the pointer the condition variable was
// created with. The cases, each on fresh objects:
// - the mutex held once, then its count word set to 0 before a wait
// - the mutex held once, then its owner word set to 0 before a wait
// - a condition variable created with a copy of the mutex's work area: a wait with the original
//   held, a wait with the copy held, and the words of both afterwards
// - a thread T2 queued for the mutex, then T1 signaled while it waits on the condition variable, so
//   both are queued, then the main thread's unlock and the hand over from T2 to T1, with the words
//   printed after each step
// - a signal by a thread that doesn't own the mutex, while the mutex is free, and the words
//   before and after it
// The call results and the words are read before any print, since a print sleeps and lets the
// waiters run. The waiters run below the main thread on core 0, so none of them runs between a call
// and the reads after it. Every wait is bounded by a timeout.
//
// On a PS Vita TV on firmware 3.65 a wait with the count word at 0 fails with 0x80028184 and one with
// the owner word at 0 fails with 0x80028186, both at once with the timeout and the words as they
// were. The condition variable created with a copy names the original in its info and waits with
// the original's work area, so a wait
// with the original held times out with 0x80028005 and the original held, the copy's words don't
// change, and a wait with only the copy held fails with 0x80028186. With T2 and T1 queued the
// mutex's wait count is 2, the main thread's unlock gives the mutex to T2 with a wait count of 1
// and a count of 1, and T2's unlock gives it to T1 with a wait count of 0. A signal by a thread
// that doesn't own the mutex returns 0 and only wakes the waiter, so right after the signal the
// words are all 0 and T1 takes the free mutex when it runs.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
#define COND_US 4000000
#define GATE_US 4000000

static SceKernelLwMutexWork mutex;
static SceKernelLwCondWork cond;
static SceUID gate1, gate2, main_thread, t1, t2;
static volatile int t1_wait, t1_unlock, t2_lock, t2_unlock;

static void set_word(SceKernelLwMutexWork *work, int index, unsigned int value) {
    ((volatile unsigned int *)work)[index] = value;
}

static unsigned int get_word(const SceKernelLwMutexWork *work, int index) {
    return ((const volatile unsigned int *)work)[index];
}

static SceUInt32 wait_type_of(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    if (sceKernelGetThreadInfo(thread, &info) < 0 || !(info.status & SCE_THREAD_WAITING))
        return 0;
    return info.waitType & ~WAIT_TYPE_CB;
}

static void pass_gate(SceUID gate) {
    SceUInt timeout = GATE_US;
    sceKernelWaitSema(gate, 1, &timeout);
}

static void lock_mutex(void) {
    SceUInt timeout = TEST_WAIT_US;
    sceKernelLockLwMutex(&mutex, 1, &timeout);
}

// T1 locks the mutex and waits on the condition variable, then holds the mutex at gate1 and unlocks
static int t1_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    lock_mutex();
    SceUInt timeout = COND_US;
    t1_wait = sceKernelWaitLwCond(&cond, &timeout);
    pass_gate(gate1);
    t1_unlock = sceKernelUnlockLwMutex(&mutex, 1);
    return 0;
}

// T2 locks the mutex, then holds it at gate2 and unlocks
static int t2_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt timeout = TEST_WAIT_US;
    t2_lock = sceKernelLockLwMutex(&mutex, 1, &timeout);
    pass_gate(gate2);
    t2_unlock = sceKernelUnlockLwMutex(&mutex, 1);
    return 0;
}

static SceUID start_pinned(SceKernelThreadEntry entry) {
    const SceUID thread = sceKernelCreateThread("waiter", entry, WAITER_PRIORITY, 0x4000, 0,
        SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(thread, 0, NULL);
    return thread;
}

typedef struct {
    unsigned int owner, waiters, count;
} Words;

static Words read_words(void) {
    return (Words){ get_word(&mutex, 0), get_word(&mutex, 1), get_word(&mutex, 2) };
}

// Prints word 0 compared with the main thread, T1, T2 and 0, and words 1 and 2 as numbers
static void print_read_words(const char *step, Words words) {
    const unsigned int owner = words.owner;
    const unsigned int waiters = words.waiters;
    const unsigned int count = words.count;
    PRINTF(owner == (unsigned int)main_thread, "%s: word 0 is the main thread", step);
    PRINTF(owner == (unsigned int)t1, "%s: word 0 is T1", step);
    PRINTF(owner == (unsigned int)t2, "%s: word 0 is T2", step);
    PRINTF(owner == 0, "%s: word 0 is 0", step);
    PRINTF(waiters, "%s: word 1", step);
    PRINTF(count, "%s: word 2", step);
}

static void print_words(const char *step) {
    print_read_words(step, read_words());
}

static void reset(void) {
    sceKernelCreateLwMutex(&mutex, "mutex", 0, 0, NULL);
    sceKernelCreateLwCond(&cond, "cond", 0, &mutex, NULL);
    gate1 = sceKernelCreateSema("gate1", 0, 0, 1, NULL);
    gate2 = sceKernelCreateSema("gate2", 0, 0, 1, NULL);
    t1_wait = t1_unlock = t2_lock = t2_unlock = 0xDEAD;
    // Threads that don't exist yet compare unequal to every word
    t1 = t2 = -1;
}

static void cleanup(void) {
    sceKernelDeleteLwCond(&cond);
    sceKernelDeleteLwMutex(&mutex);
    sceKernelDeleteSema(gate1);
    sceKernelDeleteSema(gate2);
}

// The main thread holds the mutex once and the given word is set to value before it waits
static void case_forged_word(const char *name, int word, unsigned int value, unsigned int restore) {
    reset();
    lock_mutex();
    set_word(&mutex, word, value);
    SceUInt32 timeout = COND_US;
    const int result = sceKernelWaitLwCond(&cond, &timeout);
    const int unchanged = timeout == COND_US;
    PRINTF(result, "%s: the wait", name);
    PRINTF(unchanged, "%s: the timeout is unchanged", name);
    print_words(name);
    set_word(&mutex, word, restore);
    PRINTF(sceKernelUnlockLwMutex(&mutex, 1), "%s: the unlock after putting the word back", name);
    cleanup();
}

// The condition variable is created with a copy of the mutex's work area
static void case_copy(void) {
    static SceKernelLwMutexWork copy, snapshot;
    sceKernelCreateLwMutex(&mutex, "mutex", 0, 0, NULL);
    sceClibMemcpy(&copy, &mutex, sizeof(copy));
    sceClibMemcpy(&snapshot, &mutex, sizeof(snapshot));
    sceKernelCreateLwCond(&cond, "cond", 0, &copy, NULL);
    LwCondInfo info = { .size = sizeof(info) };
    PRINT("info of the condition variable made with a copy", sceKernelGetLwCondInfo(&cond, &info));
    PRINT("it names the original", info.lwMutex == &mutex);
    PRINT("it names the copy", info.lwMutex == &copy);

    lock_mutex();
    SceUInt32 timeout = 0;
    PRINT("copy: wait with the original held", sceKernelWaitLwCond(&cond, &timeout));
    PRINT("copy: the original's word 0 is the main thread", get_word(&mutex, 0) == (unsigned int)main_thread);
    PRINT("copy: the original's word 2", get_word(&mutex, 2));
    PRINT("copy: the copy is as it was", sceClibMemcmp(&copy, &snapshot, sizeof(copy)) == 0);
    PRINT("copy: unlock the original", sceKernelUnlockLwMutex(&mutex, 1));

    PRINT("copy: lock the copy", sceKernelLockLwMutex(&copy, 1, NULL));
    timeout = 0;
    PRINT("copy: wait with only the copy held", sceKernelWaitLwCond(&cond, &timeout));
    PRINT("copy: the copy's word 0 is the main thread", get_word(&copy, 0) == (unsigned int)main_thread);
    PRINT("copy: the copy's word 2", get_word(&copy, 2));
    PRINT("copy: the original's word 0 is 0", get_word(&mutex, 0) == 0);
    PRINT("copy: unlock the copy", sceKernelUnlockLwMutex(&copy, 1));
    sceKernelDeleteLwCond(&cond);
    sceKernelDeleteLwMutex(&mutex);
}

// T2 queues for the mutex, then T1 is signaled while it relocks, so both are queued
static void case_two_queued(void) {
    reset();
    t1 = start_pinned(t1_entry);
    TEST_WAIT_FOR(wait_type_of(t1) == WAIT_TYPE_LW_COND);
    lock_mutex();
    t2 = start_pinned(t2_entry);
    TEST_WAIT_FOR(wait_type_of(t2) == WAIT_TYPE_LW_MUTEX);
    print_words("T2 queued for the mutex");
    PRINT("signal", sceKernelSignalLwCond(&cond));
    TEST_WAIT_FOR(wait_type_of(t1) == WAIT_TYPE_LW_COND_MUTEX);
    print_words("T1 queued behind T2");
    const int unlocked = sceKernelUnlockLwMutex(&mutex, 1);
    const Words after_unlock = read_words();
    PRINT("the main thread's unlock", unlocked);
    print_read_words("right after the unlock", after_unlock);
    TEST_WAIT_FOR(test_in_wait(t2, WAIT_TYPE_SEMA, gate2));
    print_words("T2 holds the mutex");
    sceKernelSignalSema(gate2, 1);
    TEST_WAIT_FOR(test_in_wait(t1, WAIT_TYPE_SEMA, gate1));
    print_words("T1 holds the mutex");
    sceKernelSignalSema(gate1, 1);
    test_join_thread(t1);
    test_join_thread(t2);
    print_words("both are done");
    PRINT("T1's wait", t1_wait);
    PRINT("T1's unlock", t1_unlock);
    PRINT("T2's lock", t2_lock);
    PRINT("T2's unlock", t2_unlock);
    cleanup();
}

// The main thread signals while the mutex is free, so it doesn't own it
static void case_signal_without_mutex(void) {
    reset();
    t1 = start_pinned(t1_entry);
    TEST_WAIT_FOR(wait_type_of(t1) == WAIT_TYPE_LW_COND);
    print_words("T1 waits, the mutex is free");
    const int signaled = sceKernelSignalLwCond(&cond);
    const Words after_signal = read_words();
    PRINT("signal by a thread without the mutex", signaled);
    print_read_words("right after the signal", after_signal);
    PRINT("signal all with nobody waiting", sceKernelSignalLwCondAll(&cond));
    TEST_WAIT_FOR(test_in_wait(t1, WAIT_TYPE_SEMA, gate1));
    print_words("T1 holds the mutex");
    sceKernelSignalSema(gate1, 1);
    test_join_thread(t1);
    PRINT("T1's wait", t1_wait);
    PRINT("T1's unlock", t1_unlock);
    cleanup();
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);
    main_thread = sceKernelGetThreadId();

    case_forged_word("count word 0", 2, 0, 1);
    case_forged_word("owner word 0", 0, 0, (unsigned int)main_thread);
    case_copy();
    case_two_queued();
    case_signal_without_mutex();

    test_exit();
    return 0;
}
