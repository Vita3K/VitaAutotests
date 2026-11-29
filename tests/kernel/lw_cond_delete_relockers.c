// Deleting a lightweight condition variable while several waiters were signaled and relock the
// mutex, and what the deleted condition variable's calls give. Every case runs on fresh objects.
// The waiters run on core 0 below the main thread, so one a call wakes doesn't run until the main
// thread blocks. Each waiter locks the mutex, waits on the condition variable for at most 4 s, and
// then records its turn, its wait result and whether it owns the mutex, and unlocks the mutex.
// The cases:
// - W1 and W2 wait, the main thread locks the mutex, signals all, waits until both wait for the
//   mutex, deletes the condition variable and unlocks the mutex. After the delete the main thread
//   calls a wait, signal, signal all and signal to with the deleted condition variable.
// - W1 and W2 wait, the main thread locks the mutex, signals all, deletes the condition variable
//   and unlocks the mutex before they run, with the results printed afterwards
// - W1 waits with callbacks, the main thread locks the mutex and signals, W1 waits for the mutex,
//   a callback is notified so W1 blocks in its callback, then the main thread deletes the
//   condition variable, unlocks the mutex and lets the callback return
//
// On a PS Vita TV on firmware 3.65 a waiter that waits for the mutex when the condition variable
// is deleted still gets 0 with the mutex, in the order it waited, and each unlock gives 0. Waiters
// signaled before they ran get 0 in the order they waited but without the mutex, so each of their
// unlocks fails with 0x80028186. A wait on the deleted condition variable fails with 0x800281C1
// and so does a signal to a thread of it, but a signal to thread 0 fails with 0x80028022 before
// the condition variable is looked up.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
#define COND_US 4000000
#define GATE_US 4000000
#define NOT_SET 0xDEAD

static SceKernelLwMutexWork mutex;
static SceKernelLwCondWork cond;
static SceUID callback_gate, callback;
static SceUID waiters[2];
static volatile int turns;
static volatile int turn[2], result[2], owned[2], unlocks[2];
static int use_callbacks;

static SceUInt32 wait_type_of(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    if (sceKernelGetThreadInfo(thread, &info) < 0 || !(info.status & SCE_THREAD_WAITING))
        return 0;
    return info.waitType & ~WAIT_TYPE_CB;
}

static int callback_entry(int notify_id, int count, int arg, void *common) {
    (void)notify_id;
    (void)count;
    (void)arg;
    (void)common;
    SceUInt timeout = GATE_US;
    sceKernelWaitSema(callback_gate, 1, &timeout);
    return 0;
}

// Locks the mutex, waits on the condition variable and records what the wait left
static int waiter_entry(SceSize args, void *argp) {
    (void)args;
    const int index = *(const int *)argp;
    if (use_callbacks)
        callback = sceKernelCreateCallback("callback", 0, callback_entry, NULL);
    SceUInt timeout = TEST_WAIT_US;
    sceKernelLockLwMutex(&mutex, 1, &timeout);
    timeout = COND_US;
    result[index] = use_callbacks ? sceKernelWaitLwCondCB(&cond, &timeout)
                                  : sceKernelWaitLwCond(&cond, &timeout);
    turn[index] = ++turns;
    LwMutexInfo info = { .size = sizeof(info) };
    sceKernelGetLwMutexInfo(&mutex, &info);
    owned[index] = info.currentOwnerId == sceKernelGetThreadId();
    unlocks[index] = sceKernelUnlockLwMutex(&mutex, 1);
    if (use_callbacks)
        sceKernelDeleteCallback(callback);
    return 0;
}

static void reset(int callbacks) {
    sceKernelCreateLwMutex(&mutex, "mutex", 0, 0, NULL);
    sceKernelCreateLwCond(&cond, "cond", 0, &mutex, NULL);
    callback_gate = sceKernelCreateSema("callback gate", 0, 0, 1, NULL);
    turns = 0;
    use_callbacks = callbacks;
    for (int i = 0; i < 2; i++)
        turn[i] = result[i] = owned[i] = unlocks[i] = NOT_SET;
}

// Starts waiter index and waits until it waits on the condition variable
static void start_waiter(int index) {
    static int indexes[2] = { 0, 1 };
    waiters[index] = sceKernelCreateThread("waiter", waiter_entry, WAITER_PRIORITY, 0x4000, 0,
        SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(waiters[index], sizeof(int), &indexes[index]);
    TEST_WAIT_FOR(wait_type_of(waiters[index]) == WAIT_TYPE_LW_COND);
}

// Joins the first count waiters and prints what each recorded, then deletes the mutex
static void finish(const char *name, int count) {
    for (int i = 0; i < count; i++) {
        test_join_thread(waiters[i]);
        PRINTF(turn[i], "%s: waiter %d's turn", name, i + 1);
        PRINTF(result[i], "%s: waiter %d's wait", name, i + 1);
        PRINTF(owned[i], "%s: waiter %d owns the mutex after it", name, i + 1);
        PRINTF(unlocks[i], "%s: waiter %d's unlock", name, i + 1);
    }
    sceKernelDeleteLwMutex(&mutex);
    sceKernelDeleteSema(callback_gate);
}

static void case_delete_while_relocking(void) {
    const char *name = "delete while relocking";
    reset(0);
    start_waiter(0);
    start_waiter(1);
    sceKernelLockLwMutex(&mutex, 1, NULL);
    PRINTF(sceKernelSignalLwCondAll(&cond), "%s: signal all", name);
    TEST_WAIT_FOR(wait_type_of(waiters[0]) == WAIT_TYPE_LW_COND_MUTEX
        && wait_type_of(waiters[1]) == WAIT_TYPE_LW_COND_MUTEX);
    PRINTF(sceKernelDeleteLwCond(&cond), "%s: delete the condition variable", name);
    SceUInt32 timeout = COND_US;
    PRINTF(sceKernelWaitLwCond(&cond, &timeout), "%s: a wait on it", name);
    PRINTF(sceKernelSignalLwCond(&cond), "%s: a signal to it", name);
    PRINTF(sceKernelSignalLwCondAll(&cond), "%s: a signal all to it", name);
    PRINTF(sceKernelSignalLwCondTo(&cond, waiters[0]), "%s: a signal to a waiter", name);
    PRINTF(sceKernelSignalLwCondTo(&cond, sceKernelGetThreadId()), "%s: a signal to this thread", name);
    PRINTF(sceKernelSignalLwCondTo(&cond, 0x12345), "%s: a signal to an unknown thread", name);
    PRINTF(sceKernelSignalLwCondTo(&cond, 0), "%s: a signal to thread 0", name);
    PRINTF(sceKernelUnlockLwMutex(&mutex, 1), "%s: the main thread's unlock", name);
    finish(name, 2);
}

static void case_delete_before_run(void) {
    const char *name = "delete before they run";
    reset(0);
    start_waiter(0);
    start_waiter(1);
    sceKernelLockLwMutex(&mutex, 1, NULL);
    // Nothing is printed until the unlock, since a print sleeps and lets the waiters run
    const int signal_all = sceKernelSignalLwCondAll(&cond);
    const int deleted = sceKernelDeleteLwCond(&cond);
    const int unlocked = sceKernelUnlockLwMutex(&mutex, 1);
    PRINTF(signal_all, "%s: signal all", name);
    PRINTF(deleted, "%s: delete the condition variable", name);
    PRINTF(unlocked, "%s: the main thread's unlock", name);
    finish(name, 2);
}

static void case_delete_during_callback(void) {
    const char *name = "delete during a callback";
    reset(1);
    start_waiter(0);
    sceKernelLockLwMutex(&mutex, 1, NULL);
    PRINTF(sceKernelSignalLwCond(&cond), "%s: signal", name);
    TEST_WAIT_FOR(wait_type_of(waiters[0]) == WAIT_TYPE_LW_COND_MUTEX);
    PRINTF(sceKernelNotifyCallback(callback, 1), "%s: the notify", name);
    TEST_WAIT_FOR(test_in_wait(waiters[0], WAIT_TYPE_SEMA, callback_gate));
    PRINTF(sceKernelDeleteLwCond(&cond), "%s: delete the condition variable", name);
    PRINTF(sceKernelUnlockLwMutex(&mutex, 1), "%s: the main thread's unlock", name);
    sceKernelSignalSema(callback_gate, 1);
    finish(name, 1);
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);

    case_delete_while_relocking();
    case_delete_before_run();
    case_delete_during_callback();

    test_exit();
    return 0;
}
