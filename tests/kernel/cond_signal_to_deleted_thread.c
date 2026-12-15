// What sceKernelSignalCondTo returns for a thread UID whose thread has ended, and then for the same
// UID after the thread is deleted.
//
// Cases:
//   1. A thread ends at once, and its end is waited for. Signal its UID on a condition.
//   2. The thread is deleted, and the same UID is signaled on the condition again.
//
// On a PS Vita TV on firmware 3.65 the signal to the ended thread gives 0x80028022
// (ILLEGAL_THREAD_ID), and the signal to the deleted thread gives 0x80028021 (UNKNOWN_THREAD_ID).
#include "test.h"
#include "threadmgr_extra.h"

// Returns at once, so the thread ends right after it starts
static int return_at_once(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0;
}

int main(void) {
    SceUInt timeout;

    SceUID mutex = sceKernelCreateMutex("mutex", 0, 0, NULL);
    SceUID cond = sceKernelCreateCond("cond", 0, mutex, NULL);

    // Case 1: the thread has ended, but it is not deleted yet
    SceUID thread = test_start_thread(return_at_once);
    timeout = TEST_WAIT_US;
    PRINT("wait for the end of the thread", sceKernelWaitThreadEnd(thread, NULL, &timeout));
    PRINT("signal the ended thread", sceKernelSignalCondTo(cond, thread));

    // Case 2: the thread is deleted, and the same UID is signaled again
    PRINT("delete the ended thread", sceKernelDeleteThread(thread));
    PRINT("signal the deleted thread", sceKernelSignalCondTo(cond, thread));

    sceKernelDeleteCond(cond);
    sceKernelDeleteMutex(mutex);
    test_exit();
    return 0;
}
