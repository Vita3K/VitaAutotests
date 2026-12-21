// A THREAD_ATTR_VM worker loads from address 4 and stops with a data abort. The main thread then
// suspends it for ForVM while its exception record is still queued. The cases:
// - the start of the worker, then a wait for its end with a 200 ms timeout
// - the worker's status once it stopped
// - a ForVM suspend of the stopped worker
// - a ForVM resume, and the worker's status again
// - a wait for the exception, with the record of the worker and its type
// - a second ForVM resume, after which the worker runs again, loads again and faults at the same
//   instruction
// - a second wait for the exception, with the record of the worker and its type
//
// On a PS Vita TV on firmware 3.65 the worker stops with the status 0x100. The ForVM suspend
// returns 2 and the first resume returns 1, and the worker still shows 0x100 after it. The first
// wait gives the worker's record with type 1. The second resume returns 0, and the second wait
// gives a record of the worker with type 1 again.
#include "vm_fault.h"

// Loads from address 4. No memory block maps that address.
__attribute__((naked, target("arm"), unused)) static int vm_worker_load(SceSize, void *) {
    __asm__ volatile("mov r0, #4\n\tldr r0, [r0]\n\tbx lr");
}

// Returns the status of the thread, or 0 if the thread info can't be read
static int worker_status(SceUID worker) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    if (sceKernelGetThreadInfo(worker, &info) != 0)
        return 0;
    return (int)info.status;
}

int main(void) {
    const SceUID worker = sceKernelCreateThread("worker", vm_worker_load, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, THREAD_ATTR_VM, 0, NULL);
    PRINT("create the worker", test_created(worker));
    const int start = sceKernelStartThread(worker, 0, NULL);
    PRINT("start the worker", start);
    if (start != 0)
        test_exit();

    // The worker stops at its fault and never ends, so this wait ends by the timeout
    SceUInt timeout = 200000;
    PRINT("wait for the worker's end", sceKernelWaitThreadEnd(worker, NULL, &timeout));
    TEST_WAIT_FOR(worker_status(worker) == 0x100);
    PRINT("the worker's status", worker_status(worker));

    PRINT("suspend the worker for vm", sceKernelSuspendThreadForVM(worker));
    PRINT("resume the worker for vm", sceKernelResumeThreadForVM(worker));
    PRINT("the worker's status after one resume", worker_status(worker));

    VmExceptionInfo info = { .size = sizeof(info) };
    timeout = TEST_WAIT_US;
    PRINT("wait for the first exception", sceKernelWaitException(1, &info, &timeout));
    PRINT("the first record is of the worker", info.thread == worker);
    PRINT("the first record type", info.type);

    PRINT("resume the worker for vm again", sceKernelResumeThreadForVM(worker));

    VmExceptionInfo again = { .size = sizeof(again) };
    timeout = TEST_WAIT_US;
    PRINT("wait for the second exception", sceKernelWaitException(1, &again, &timeout));
    PRINT("the second record is of the worker", again.thread == worker);
    PRINT("the second record type", again.type);

    // The worker stays stopped after its last fault, so the process exit is what ends it
    test_exit();
    return 0;
}
