// sceKernelWaitException with a NULL info pointer and with a NULL timeout. The cases:
// - a worker loads from address 4 and stops with a data abort record queued and no waiter. The main
//   thread waits for the worker to end with a timeout and reads the worker's status.
// - a wait for type 2 with a NULL info pointer
// - a wait for type 1 with a NULL info pointer and a NULL timeout, in a thread of its own, and the
//   main thread waits for that thread with a timeout
// - a wait for type 1 with an info block after that
//
// On a PS Vita TV on firmware 3.65 the wait for the worker's end gives 0x80028005 (WAIT_TIMEOUT)
// and the worker's status is 0x100. The wait for type 2 with a NULL info pointer gives 0x8002000C
// (ILLEGAL_TYPE). The wait for type 1 with a NULL info pointer ends in time with 0, and the wait
// for type 1 after it gives WAIT_TIMEOUT, so the record was taken.
#include "vm_fault.h"

// Loads from address 4, which no memory block maps
__attribute__((naked, target("arm"))) static int vm_worker_load(SceSize, void *) {
    __asm__ volatile("mov r0, #4\n\tldr r0, [r0]\n\tbx lr");
}

// Short, so the wait for the worker's end times out quickly
#define SHORT_WAIT_US 200000

static SceUID null_done;
static volatile int null_result;

// Takes the queued data abort record with a NULL info pointer and a NULL timeout
static int null_take_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    null_result = sceKernelWaitException(1, NULL, NULL);
    sceKernelSignalSema(null_done, 1);
    return 0;
}

int main(void) {
    null_done = sceKernelCreateSema("null done", 0, 0, 1, NULL);

    const SceUID worker = sceKernelCreateThread("worker", vm_worker_load, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, THREAD_ATTR_VM, 0, NULL);
    PRINT("create the worker", test_created(worker));
    PRINT("start the worker", sceKernelStartThread(worker, 0, NULL));

    // The worker faults and stays suspended, so this wait runs out
    SceUInt timeout = SHORT_WAIT_US;
    PRINT("wait for the worker to end", sceKernelWaitThreadEnd(worker, NULL, &timeout));

    SceKernelThreadInfo thread = { .size = sizeof(thread) };
    TEST_WAIT_FOR(sceKernelGetThreadInfo(worker, &thread) == 0 && thread.status == 0x100);
    PRINT("the worker's status", thread.status);

    // A type that isn't one of the masks is refused even when there is no info block
    timeout = TEST_WAIT_US;
    PRINT("wait for type 2 with no info block", sceKernelWaitException(2, NULL, &timeout));

    // The record is already queued, so the take returns at once. The take runs in a thread of its
    // own, and the main thread waits for it with a timeout, so a take that blocks can't hang the test.
    // A take that doesn't end is left to the process exit, since it can't be joined.
    const SceUID taker = test_start_thread(null_take_entry);
    SceUInt sema_timeout = TEST_WAIT_US;
    const int taken_in_time = sceKernelWaitSema(null_done, 1, &sema_timeout) == 0;
    PRINT("the take with no info block ended in time", taken_in_time);
    if (taken_in_time) {
        // The taker is joined before its result is read, so nothing else is running when it is read
        test_join_thread(taker);
        PRINT("the take with no info block gave", null_result);
    }

    // The take above removed the record, so this wait finds nothing and times out
    VmExceptionInfo info = { .size = sizeof(info) };
    timeout = SHORT_WAIT_US;
    PRINT("wait for type 1 after the take", sceKernelWaitException(1, &info, &timeout));

    sceKernelDeleteSema(null_done);
    sceKernelDeleteThread(worker);
    test_exit();
    return 0;
}
