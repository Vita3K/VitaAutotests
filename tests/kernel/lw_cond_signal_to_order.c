// The checks of a lightweight condition signal to one thread and their order, through the libkernel
// call sceKernelSignalLwCondTo and through the syscall it reaches. A thread W waits on the condition
// with a 2 s timeout, a thread T waits on a semaphore, and the main thread signals. Work areas are a
// live condition, one whose UID word is -1, one whose UID word is a semaphore, a NULL one and one at
// address 0x10. Thread ids are 0, the main thread, an id of no object, the semaphore, T and W. The
// cases, each through both entries:
// - a NULL work area with thread 0, the area at 0x10 with thread 0
// - the -1 area with thread 0, and with an id of no object
// - the live condition with an id of no object, with the main thread, with the semaphore and with T
// - the semaphore area with the main thread and with T
// - last, the live condition with W, then W's wait result
//
// On a PS Vita TV on firmware 3.65 both entries give the same result in each case. The area at 0x10
// gives 0x80022005 and a NULL area 0x80020006. Thread 0 gives 0x80028022 before the UID of the area
// is looked up. An area whose UID word is no object gives 0x800281C1 before the thread id is looked
// up, and then an id of no object gives 0x80028021. The main thread gives 0x80028022 before the
// class of either UID is checked, so also with the semaphore area. A semaphore as the thread gives
// 0x80028021, the semaphore area with T gives 0x800281C1, and T, which doesn't wait on the
// condition, gives 0x80028022. W keeps waiting through all of them, and the signal to W gives 0 and
// ends its wait with 0.
#include <psp2/kernel/threadmgr.h>

#include "syscalls.h"
#include "test.h"
#include "threadmgr_extra.h"

static SceKernelLwMutexWork mutex;
static SceKernelLwCondWork cond;
static SceUID gate;
static volatile int wait_result = 0xDEAD;

static int waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    sceKernelLockLwMutex(&mutex, 1, NULL);
    SceUInt32 timeout = TEST_WAIT_US;
    wait_result = sceKernelWaitLwCond(&cond, &timeout);
    sceKernelUnlockLwMutex(&mutex, 1);
    return 0;
}

static int sleeper(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = TEST_WAIT_US;
    sceKernelWaitSema(gate, 1, &timeout);
    return 0;
}

static SceUInt32 wait_type_of(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    sceKernelGetThreadInfo(thread, &info);
    return info.waitType;
}

// Signals through both entries and prints both results
static void both(const char *label, SceKernelLwCondWork *work, SceUID thread) {
    PRINTF(sceKernelSignalLwCondTo(work, thread), "%s, libkernel call", label);
    PRINTF(syscall_signal_lw_cond_to(work, thread), "%s, syscall", label);
}

int main(void) {
    const SceUID main_thread = sceKernelGetThreadId();
    sceKernelCreateLwMutex(&mutex, "mutex", 0, 0, NULL);
    sceKernelCreateLwCond(&cond, "cond", 0, &mutex, NULL);
    gate = sceKernelCreateSema("gate", 0, 0, 1, NULL);
    static int minus_one[4] = { -1, -1, 0, 0 };
    static int sema_area[4];
    sema_area[0] = gate;
    const SceUID no_object = 0x12345;

    const SceUID t = test_start_thread(sleeper);
    const SceUID w = test_start_thread(waiter);
    TEST_WAIT_FOR(wait_type_of(t) == WAIT_TYPE_SEMA && wait_type_of(w) == WAIT_TYPE_LW_COND);

    both("the area at 0x10 and thread 0", (SceKernelLwCondWork *)0x10, 0);
    both("the -1 area and thread 0", (SceKernelLwCondWork *)minus_one, 0);
    both("the -1 area and an id of no object", (SceKernelLwCondWork *)minus_one, no_object);
    both("the condition and an id of no object", &cond, no_object);
    both("the condition and the main thread", &cond, main_thread);
    both("the condition and the semaphore", &cond, gate);
    both("the condition and T, which doesn't wait on it", &cond, t);
    both("the semaphore area and the main thread", (SceKernelLwCondWork *)sema_area, main_thread);
    both("the semaphore area and T", (SceKernelLwCondWork *)sema_area, t);
    PRINT("W still waits", wait_type_of(w) == WAIT_TYPE_LW_COND);
    both("a NULL area and thread 0", NULL, 0);

    PRINT("the condition and W, libkernel call", sceKernelSignalLwCondTo(&cond, w));
    test_join_thread(w);
    PRINT("W's wait", wait_result);

    sceKernelSignalSema(gate, 1);
    test_join_thread(t);
    sceKernelDeleteLwCond(&cond);
    sceKernelDeleteLwMutex(&mutex);
    sceKernelDeleteSema(gate);
    test_exit();
    return 0;
}
