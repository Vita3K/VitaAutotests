// A thread event handler registered for a thread that has ended but not been deleted, and for the
// UID of a deleted thread. The cases:
// - Create a worker that returns 7, start it, and wait for its end with a 5 second timeout. The
//   wait result and the worker's exit status are printed.
// - Register a handler for the start and exit events of the ended worker, and print the result.
// - Print the handler run count before the worker is deleted.
// - Delete the worker and print the result.
// - Print the handler run count after the delete.
// - Register a handler for the deleted worker's UID and print the result.
// The handler counts its runs and makes no calls.
//
// On a PS Vita TV on firmware 3.65 the worker ends with 7. The registration for the ended worker
// works, and the handler never runs, before or after the delete. The registration for the deleted
// worker's UID gives 0x80028021 (UNKNOWN_THREAD_ID).
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

static volatile int handler_runs;

static int handler(SceInt32 type, SceUID thread_id, SceInt32 arg, void *common) {
    (void)type;
    (void)thread_id;
    (void)arg;
    (void)common;
    handler_runs++;
    return 0;
}

static int returns_7(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 7;
}

int main(void) {
    const SceUID worker = sceKernelCreateThread("worker", returns_7, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, 0, NULL);
    PRINT("create the worker", test_created(worker));
    sceKernelStartThread(worker, 0, NULL);

    // Waits for the worker's end, which is bounded at 5 seconds
    SceUInt32 timeout = 5000000;
    SceInt32 status = 0;
    PRINT("wait for the end", sceKernelWaitThreadEnd(worker, &status, &timeout));
    PRINT("the worker's exit status", status);

    // The worker has ended but is not deleted yet
    const SceUID late = sceKernelRegisterThreadEventHandler("late", worker, SCE_KERNEL_THREAD_EVENT_TYPE_START | SCE_KERNEL_THREAD_EVENT_TYPE_EXIT, handler, NULL);
    PRINT("register for the ended thread", test_created(late));

    const int runs_before_delete = handler_runs;
    PRINT("runs before the delete", runs_before_delete);

    PRINT("delete the ended thread", sceKernelDeleteThread(worker));

    PRINT("runs after the delete", handler_runs);

    // The worker's UID is gone now
    const SceUID again = sceKernelRegisterThreadEventHandler("again", worker, SCE_KERNEL_THREAD_EVENT_TYPE_START | SCE_KERNEL_THREAD_EVENT_TYPE_EXIT, handler, NULL);
    PRINT("register for the deleted thread", test_created(again));
    if (again >= 0)
        sceKernelUnregisterThreadEventHandler(again);

    // Removes the handler of the ended worker, so nothing is left registered. The result is not printed.
    if (late >= 0)
        sceKernelUnregisterThreadEventHandler(late);

    test_exit();
    return 0;
}
