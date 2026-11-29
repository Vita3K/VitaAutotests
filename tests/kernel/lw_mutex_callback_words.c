// The work area words and the waiter count of a lightweight mutex while a thread W that locks it
// with sceKernelLockLwMutexCB leaves its wait for callbacks. The main thread holds the mutex once,
// W queues for it, and the main thread notifies W's callback. W runs at 0xB0 and the main thread at
// 0x60, both on core 0, so W only runs while the main thread waits. The cases:
// - two notifies of a callback that returns at once. After the queueing and after each notify the
//   test prints word 1, the waiter count and the runs of the callback. Then the main thread
//   unlocks, which hands the mutex to W, and the test prints the words while W holds it, and
//   after W unlocked it
// - a notify of a callback that blocks on a semaphore. While W is out of the queue the test prints
//   word 1 and the waiter count. After the callback returned and W queued again it prints them
//   again, then the main thread unlocks and the test prints the words while W holds the mutex
// - the same notify, but the main thread unlocks while W's callback blocks, so the mutex is free
//   when W comes back. The test prints the words after that unlock and while W holds the mutex
// - a callback that becomes pending after the main thread's unlock handed the mutex to W, before W
//   runs. The callback returns -1. The test prints W's lock result, the runs of the callback and
//   the words
//
// On a PS Vita TV on firmware 3.65 every take that finds the mutex held raises word 1 by 1, so word
// 1 is 1 once W queued and grows by 1 for every time W comes back from a callback, and the waiter
// count stays 1. While W's callback blocks, W is out of the queue and the waiter count is 0, while
// word 1 keeps the 1. When the main thread unlocks to a queued W, word 1 becomes 0 and word 2 is 1
// with W's UID in word 0. When the mutex is free as W comes back, W takes it without touching word
// 1, so the 1 stays. A callback that becomes pending after the hand over runs once before W's lock
// returns, W keeps the mutex and its lock gives 0.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
#define LOCK_TIMEOUT (3 * TEST_WAIT_US)

static SceKernelLwMutexWork mutex;
static SceUID callback, callback_gate, hold_gate, mutex_uid, waiter;
static volatile int runs, callback_blocks, callback_result, waiter_locked;
static volatile int lock_result, unlock_result;

static int counting_callback(int notify_id, int count, int arg, void *common) {
    (void)notify_id;
    (void)count;
    (void)arg;
    (void)common;
    runs++;
    if (callback_blocks) {
        SceUInt32 timeout = TEST_WAIT_US;
        sceKernelWaitSema(callback_gate, 1, &timeout);
    }
    return callback_result;
}

// Creates its callback, locks the mutex with callbacks and holds it at the hold gate if it got it
static int waiter_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    callback = sceKernelCreateCallback("callback", 0, counting_callback, NULL);
    SceUInt32 timeout = LOCK_TIMEOUT;
    lock_result = sceKernelLockLwMutexCB(&mutex, 1, &timeout);
    waiter_locked = 1;
    if (lock_result == 0) {
        timeout = TEST_WAIT_US;
        sceKernelWaitSema(hold_gate, 1, &timeout);
        unlock_result = sceKernelUnlockLwMutex(&mutex, 1);
    }
    sceKernelDeleteCallback(callback);
    return 0;
}

static unsigned int word(int i) {
    return ((const volatile unsigned int *)&mutex)[i];
}

static SceUInt32 waiters(void) {
    LwMutexInfo info = { .size = sizeof(info) };
    sceKernelGetLwMutexInfo(&mutex, &info);
    return info.numWaitThreads;
}

// Prints the words of the work area and the waiter count, with word 0 compared to owner
static void print_words(const char *step, SceUID owner) {
    PRINTF(word(0) == (unsigned int)owner, "%s: word 0 is the expected owner", step);
    PRINTF(word(1), "%s: word 1", step);
    PRINTF(word(2), "%s: word 2", step);
    PRINTF(waiters(), "%s: the waiters", step);
}

// Waits until W is queued for the mutex with callbacks
static void wait_until_queued(void) {
    TEST_WAIT_FOR(test_in_wait(waiter, WAIT_TYPE_LW_MUTEX | WAIT_TYPE_CB, mutex_uid));
}

// Creates a fresh mutex that the main thread locks once, and starts W, which queues for it
static void begin(void) {
    sceKernelCreateLwMutex(&mutex, "mutex", 0, 0, NULL);
    LwMutexInfo info = { .size = sizeof(info) };
    sceKernelGetLwMutexInfo(&mutex, &info);
    mutex_uid = info.uid;
    callback_gate = sceKernelCreateSema("callback gate", 0, 0, 1, NULL);
    hold_gate = sceKernelCreateSema("hold gate", 0, 0, 1, NULL);
    runs = callback_blocks = callback_result = waiter_locked = 0;
    lock_result = unlock_result = 0xDEAD;
    sceKernelLockLwMutex(&mutex, 1, NULL);
    waiter = sceKernelCreateThread("waiter", waiter_entry, WAITER_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(waiter, 0, NULL);
}

// Lets W end and deletes what the case made
static void finish(void) {
    sceKernelSignalSema(hold_gate, 1);
    test_join_thread(waiter);
    sceKernelDeleteSema(callback_gate);
    sceKernelDeleteSema(hold_gate);
    sceKernelDeleteLwMutex(&mutex);
}

// Notifies W's callback once the main thread knows W waits, and waits until W queued again
static void notify_and_wait(int expected_runs) {
    sceKernelNotifyCallback(callback, expected_runs);
    TEST_WAIT_FOR(runs == expected_runs && test_in_wait(waiter, WAIT_TYPE_LW_MUTEX | WAIT_TYPE_CB, mutex_uid));
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);
    const SceUID main_thread = sceKernelGetThreadId();

    // Two notifies of a callback that returns at once
    begin();
    wait_until_queued();
    print_words("two notifies: W queued", main_thread);
    notify_and_wait(1);
    PRINT("two notifies: runs after the first", runs);
    print_words("two notifies: after the first notify", main_thread);
    notify_and_wait(2);
    PRINT("two notifies: runs after the second", runs);
    print_words("two notifies: after the second notify", main_thread);
    PRINT("two notifies: the main thread's unlock", sceKernelUnlockLwMutex(&mutex, 1));
    TEST_WAIT_FOR(test_in_wait(waiter, WAIT_TYPE_SEMA, hold_gate));
    print_words("two notifies: W holds it", waiter);
    sceKernelSignalSema(hold_gate, 1);
    test_join_thread(waiter);
    PRINT("two notifies: W's lock", lock_result);
    PRINT("two notifies: W's unlock", unlock_result);
    print_words("two notifies: after W's unlock", 0);
    sceKernelDeleteSema(callback_gate);
    sceKernelDeleteSema(hold_gate);
    sceKernelDeleteLwMutex(&mutex);

    // A callback that blocks while W is out of the queue, and the main thread unlocks afterwards
    begin();
    wait_until_queued();
    callback_blocks = 1;
    sceKernelNotifyCallback(callback, 1);
    TEST_WAIT_FOR(test_in_wait(waiter, WAIT_TYPE_SEMA, callback_gate));
    PRINT("blocked callback: W waits in the callback", test_in_wait(waiter, WAIT_TYPE_SEMA, callback_gate));
    print_words("blocked callback: while W is out", main_thread);
    callback_blocks = 0;
    sceKernelSignalSema(callback_gate, 1);
    TEST_WAIT_FOR(test_in_wait(waiter, WAIT_TYPE_LW_MUTEX | WAIT_TYPE_CB, mutex_uid));
    print_words("blocked callback: W queued again", main_thread);
    PRINT("blocked callback: the main thread's unlock", sceKernelUnlockLwMutex(&mutex, 1));
    TEST_WAIT_FOR(test_in_wait(waiter, WAIT_TYPE_SEMA, hold_gate));
    print_words("blocked callback: W holds it", waiter);
    finish();
    PRINT("blocked callback: W's lock", lock_result);
    PRINT("blocked callback: W's unlock", unlock_result);

    // The main thread unlocks while W is out, so the mutex is free when W comes back
    begin();
    wait_until_queued();
    callback_blocks = 1;
    sceKernelNotifyCallback(callback, 1);
    TEST_WAIT_FOR(test_in_wait(waiter, WAIT_TYPE_SEMA, callback_gate));
    PRINT("free when W returns: the main thread's unlock", sceKernelUnlockLwMutex(&mutex, 1));
    print_words("free when W returns: after the unlock", 0);
    callback_blocks = 0;
    sceKernelSignalSema(callback_gate, 1);
    TEST_WAIT_FOR(test_in_wait(waiter, WAIT_TYPE_SEMA, hold_gate));
    print_words("free when W returns: W holds it", waiter);
    finish();
    PRINT("free when W returns: W's lock", lock_result);
    PRINT("free when W returns: W's unlock", unlock_result);

    // The callback becomes pending after the hand over, before W runs
    begin();
    wait_until_queued();
    callback_result = -1;
    // Printing waits, which lets W run, so the results are printed after the notify
    const int unlock = sceKernelUnlockLwMutex(&mutex, 1);
    const int notify = sceKernelNotifyCallback(callback, 1);
    const int runs_before = runs;
    PRINT("pending after the hand over: the main thread's unlock", unlock);
    PRINT("pending after the hand over: the notify", notify);
    PRINT("pending after the hand over: runs before W runs", runs_before);
    TEST_WAIT_FOR(waiter_locked);
    PRINT("pending after the hand over: runs after W's lock", runs);
    print_words("pending after the hand over: W's lock returned", waiter);
    finish();
    PRINT("pending after the hand over: W's lock", lock_result);

    test_exit();
    return 0;
}
