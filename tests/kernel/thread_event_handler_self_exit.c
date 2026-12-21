// Thread event handler registrations that a thread makes for itself. The cases:
// - the main thread starts a worker and waits for its end, and prints the wait result.
// - inside the worker, before it returns: target 0 with START and EXIT, printed as its result.
// - inside the worker: the worker's own UID with START and EXIT, printed as its result.
// - inside the worker: target 0 with EXIT, with a handler that counts its runs and makes no calls.
//   The returned id is kept in a global and not printed.
// - after the wait, the main thread prints how many times that EXIT handler ran, then unregisters
//   the handler and deletes the worker.
//
// On a PS Vita TV on firmware 3.65 target 0 and the worker's own UID with START and EXIT both give
// 0x80020005 (INVALID_ARGUMENT). The EXIT handler the worker registered for itself runs once.
#include <psp2/kernel/threadmgr.h>

#include "test.h"

static SceUID exit_handler_id;
static volatile int exit_runs;

// Counts its runs and makes no calls
static int exit_handler(SceInt32 type, SceUID thread_id, SceInt32 arg, void *common) {
    (void)type;
    (void)thread_id;
    (void)arg;
    (void)common;
    exit_runs++;
    return 0;
}

// Makes the three registrations, then returns
static int worker_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    const SceInt32 both = SCE_KERNEL_THREAD_EVENT_TYPE_START | SCE_KERNEL_THREAD_EVENT_TYPE_EXIT;

    const SceUID target_zero_both = sceKernelRegisterThreadEventHandler("self start exit", 0, both, exit_handler, NULL);
    PRINT("target 0 with START and EXIT", test_created(target_zero_both));

    const SceUID own_both = sceKernelRegisterThreadEventHandler("self start exit", sceKernelGetThreadId(), both, exit_handler, NULL);
    PRINT("own UID with START and EXIT", test_created(own_both));

    exit_handler_id = sceKernelRegisterThreadEventHandler("self exit", 0, SCE_KERNEL_THREAD_EVENT_TYPE_EXIT, exit_handler, NULL);
    return 0;
}

int main(void) {
    const SceUID worker = sceKernelCreateThread("self exit", worker_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, 0, NULL);

    sceKernelStartThread(worker, 0, NULL);
    SceUInt timeout = 5000000;
    PRINT("the wait for the worker's end", sceKernelWaitThreadEnd(worker, NULL, &timeout));
    PRINT("runs of the EXIT handler on the worker", exit_runs);

    if (exit_handler_id >= 0)
        sceKernelUnregisterThreadEventHandler(exit_handler_id);
    sceKernelDeleteThread(worker);

    test_exit();
    return 0;
}
