// A THREAD_ATTR_VM worker stores to address 0 and stops with a data abort. The main thread takes
// its exception record with sceKernelWaitException, resumes it with sceKernelResumeThreadForVM and
// does it a second time. Printed, for each of the two rounds:
// - the wait for the exception, whether the record is of the worker and whether its address is 0
// - the worker's status once it stopped
// - the resume's result
// The resume leaves the saved context alone, so the worker continues at the store, faults again and
// the second wait gets a new record. The worker faults again after the last resume and ends with the
// process, since no call here ends a thread stopped like that. Like thread_vm_bkpt, the line that the worker is released comes before the start, since a
// fault the process doesn't survive cuts the output there.
//
// On a PS Vita TV on firmware 3.65 the first wait returns 0 with a record of the worker and the
// address 0, and the worker's status is 0x100. The resume returns 0. The worker runs the store again
// and the second wait returns 0 with a new record of the worker, the status is 0x100 again and the
// second resume returns 0.
#include "vm_fault.h"

// Stores to address 0, which no memory block maps, and returns if the store went through
__attribute__((naked, target("arm"), unused)) static int vm_worker_store(SceSize, void *) {
    __asm__ volatile("mov r0, #0\n\tstr r0, [r0]\n\tbx lr");
}

int main(void) {
    const SceUID worker = sceKernelCreateThread("worker", vm_worker_store, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, THREAD_ATTR_VM, 0, NULL);
    PRINT("create the worker", test_created(worker));
    PRINT("release the worker", 1);
    const int start = sceKernelStartThread(worker, 0, NULL);
    if (start != 0) {
        PRINT("start the worker", start);
        test_exit();
    }

    for (int round = 1; round <= 2; round++) {
        VmExceptionInfo info = { .size = sizeof(info), .thread = -1, .address = 0xEEEEEEEE };
        SceUInt timeout = TEST_WAIT_US;
        PRINTF(sceKernelWaitException(1, &info, &timeout), "round %d: wait for the data abort", round);
        PRINTF(info.thread == worker, "round %d: the record is of the worker", round);
        PRINTF(info.address == 0, "round %d: its address is 0", round);
        SceKernelThreadInfo thread = { .size = sizeof(thread) };
        TEST_WAIT_FOR(sceKernelGetThreadInfo(worker, &thread) == 0 && thread.status == 0x100);
        PRINTF(thread.status, "round %d: the worker's status", round);
        PRINTF(sceKernelResumeThreadForVM(worker), "round %d: resume the worker", round);
    }

    test_exit();
    return 0;
}
