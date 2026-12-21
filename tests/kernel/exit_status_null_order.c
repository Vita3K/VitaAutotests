// The thread exit status call given a null status pointer, compared with the same UID given a valid
// pointer. It prints the error each call returns, for these UIDs:
// - a semaphore, which is not a thread
// - a thread that ended and was deleted after it was joined
// - a thread that ended and was joined, and is not deleted yet
// The valid pointer calls run first, and the null pointer calls last, so a null pointer that
// crashes loses no other output.
//
// On a PS Vita TV on firmware 3.65, with a valid pointer, the semaphore and the deleted thread give
// 0x80028021 (UNKNOWN_THREAD_ID), and the ended thread gives 0 and its status 1. With a null
// pointer the semaphore and the ended thread give 0x80020006 (ILLEGAL_ADDR) while the deleted
// thread gives UNKNOWN_THREAD_ID.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

static int entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0x1234;
}

int main(void) {
    // A semaphore, which is not a thread
    const SceUID sema = sceKernelCreateSema("s", 0, 0, 1, NULL);

    // A thread that ends and is then deleted
    const SceUID deleted = test_start_thread(entry);
    SceUInt timeout = TEST_WAIT_US;
    PRINT("wait for the end of the deleted thread", sceKernelWaitThreadEnd(deleted, NULL, &timeout));
    PRINT("delete the deleted thread", sceKernelDeleteThread(deleted));

    // A thread that ends and is kept
    const SceUID ended = test_start_thread(entry);
    timeout = TEST_WAIT_US;
    PRINT("wait for the end of the ended thread", sceKernelWaitThreadEnd(ended, NULL, &timeout));

    // Valid pointers first
    int status = 0;
    PRINTF(sceKernelGetThreadExitStatus(sema, &status), "the exit status of a semaphore with a valid pointer");
    PRINTF(sceKernelGetThreadExitStatus(deleted, &status), "the exit status of a deleted thread with a valid pointer");
    PRINTF(sceKernelGetThreadExitStatus(ended, &status), "the exit status of an ended thread with a valid pointer");
    PRINT("the status an ended thread gave", status == 0x1234);

    // Null pointers last
    PRINTF(sceKernelGetThreadExitStatus(sema, NULL), "the exit status of a semaphore with a null pointer");
    PRINTF(sceKernelGetThreadExitStatus(deleted, NULL), "the exit status of a deleted thread with a null pointer");
    PRINTF(sceKernelGetThreadExitStatus(ended, NULL), "the exit status of an ended thread with a null pointer");

    PRINT("delete the semaphore", sceKernelDeleteSema(sema));
    PRINT("delete the ended thread", sceKernelDeleteThread(ended));

    test_exit();
    return 0;
}
