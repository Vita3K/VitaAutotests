// Calls sceKernelSuspendThreadForVM and sceKernelResumeThreadForVM on dormant threads, with and
// without the VM attribute. The status of each thread is printed before and after the calls.
// The cases, in the order main runs them:
// - a thread without the VM attribute that was never started: its status, then a suspend and a
//   resume, each with the status after it
// - a thread without the VM attribute that ran and ended: the same calls and statuses
// - a thread with the VM attribute that was never started, as the control: the same calls and
//   statuses
// - the thread from the first case is started after the three cases, and the test prints the
//   start's result, whether it ran, and the result of its wait for the end
// Every wait has a timeout, and every thread is deleted at the end.
//
// On a PS Vita TV on firmware 3.65 every status read here is 0x00000010, before and after each
// call. Without the VM attribute, the suspend and the resume both return 0x80020008
// (ILLEGAL_PERMISSION), for the thread that was never started and for the one that ran and
// ended. The ended thread's wait for its end returns 0, and it had run. With the VM attribute,
// the suspend and the resume both return 0x80028027 (DORMANT). The thread from the first case
// then starts and returns 0, its wait for the end returns 0, and it ran.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define T_PRIORITY 0x70

static volatile int ran;

// Records that the thread ran, and ends
static int entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    ran = 1;
    return 0;
}

static SceUID make_thread(SceUInt32 attr) {
    return sceKernelCreateThread("dormant", entry, T_PRIORITY, 0x4000, attr, SCE_KERNEL_CPU_MASK_USER_0, NULL);
}

static SceUInt32 status_of(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    sceKernelGetThreadInfo(thread, &info);
    return info.status;
}

// Makes the suspend and the resume on a dormant thread, printing each result and the status after it
static void dormant_calls(const char *name, SceUID thread) {
    PRINTF(status_of(thread), "%s: its status before the suspend", name);
    PRINTF(sceKernelSuspendThreadForVM(thread), "%s: the suspend", name);
    PRINTF(status_of(thread), "%s: its status after the suspend", name);
    PRINTF(sceKernelResumeThreadForVM(thread), "%s: the resume", name);
    PRINTF(status_of(thread), "%s: its status after the resume", name);
}

int main(void) {
    // A thread without the VM attribute that was never started
    const SceUID plain = make_thread(0);
    dormant_calls("never started without vm attribute", plain);

    // A thread without the VM attribute that ran and ended
    const SceUID ended = make_thread(0);
    ran = 0;
    sceKernelStartThread(ended, 0, NULL);
    SceUInt timeout = TEST_WAIT_US;
    PRINT("ended without vm attribute: the wait for its end", sceKernelWaitThreadEnd(ended, NULL, &timeout));
    PRINT("ended without vm attribute: it ran", ran);
    dormant_calls("ended without vm attribute", ended);

    // The control, a thread with the VM attribute that was never started
    const SceUID vm = make_thread(THREAD_ATTR_VM);
    dormant_calls("never started with vm attribute, control", vm);

    // The thread from the first case runs once the refused calls are over
    ran = 0;
    PRINT("started after the refused calls: the start", sceKernelStartThread(plain, 0, NULL));
    timeout = TEST_WAIT_US;
    PRINT("started after the refused calls: the wait for its end", sceKernelWaitThreadEnd(plain, NULL, &timeout));
    PRINT("started after the refused calls: it ran", ran);

    sceKernelDeleteThread(plain);
    sceKernelDeleteThread(ended);
    sceKernelDeleteThread(vm);
    test_exit();
    return 0;
}
