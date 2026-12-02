// sceGxmInitialize and sceGxmTerminate out of order, and whether the display queue still runs each
// entry's callback once after a second sceGxmInitialize. The cases:
// - sceGxmTerminate before any sceGxmInitialize
// - sceGxmInitialize with NULL params
// - sceGxmInitialize, then sceGxmInitialize again with the same params
// - one display queue entry, then sceGxmDisplayQueueFinish on a helper thread that the main thread
//   waits a second for, and how many times the callback ran
// - sceGxmTerminate, then sceGxmTerminate again
// - sceGxmInitialize after the terminate, one more entry the same way, and sceGxmTerminate
// The callback only counts, so it does no I/O.
//
// On a PS Vita TV on firmware 3.65 sceGxmTerminate before any sceGxmInitialize and after a terminate
// gives 0x805B0000, sceGxmInitialize with NULL params gives 0x805B0004, and a second
// sceGxmInitialize gives 0x805B0001. The queue still runs each entry's callback once, and
// sceGxmInitialize after a terminate works again.
#include <psp2/gxm.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"

#define RETURN_US 1000000

static volatile int callback_runs;

static void display_callback(const void *data) {
    (void)data;
    callback_runs++;
}

static int initialize(void) {
    SceGxmInitializeParams init = { 0 };
    init.displayQueueMaxPendingCount = 2;
    init.displayQueueCallback = display_callback;
    init.displayQueueCallbackDataSize = 4;
    init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    return sceGxmInitialize(&init);
}

static int finish_result;

static int finish_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    finish_result = sceGxmDisplayQueueFinish();
    return 0;
}

// Adds one entry and waits for the queue to run it. Returns 0 if the finish didn't return.
static int run_entry(const char *name) {
    SceGxmSyncObject *old_buffer = NULL, *new_buffer = NULL;
    sceGxmSyncObjectCreate(&old_buffer);
    sceGxmSyncObjectCreate(&new_buffer);
    callback_runs = 0;
    int data = 0;
    PRINTF(sceGxmDisplayQueueAddEntry(old_buffer, new_buffer, &data), "%s: add an entry", name);
    const SceUID thread = test_start_thread(finish_entry);
    SceUInt timeout = RETURN_US;
    const int returned = sceKernelWaitThreadEnd(thread, NULL, &timeout) == 0;
    PRINTF(returned, "%s: the finish returned within a second", name);
    if (!returned)
        return 0;
    sceKernelDeleteThread(thread);
    PRINTF(finish_result, "%s: the finish", name);
    PRINTF(callback_runs, "%s: callback runs", name);
    sceGxmSyncObjectDestroy(new_buffer);
    sceGxmSyncObjectDestroy(old_buffer);
    return 1;
}

int main(void) {
    PRINT("terminate before initialize", sceGxmTerminate());
    PRINT("initialize with NULL params", sceGxmInitialize(NULL));
    PRINT("initialize", initialize());
    PRINT("initialize again", initialize());
    if (!run_entry("after the second initialize")) {
        test_exit();
        return 0;
    }
    PRINT("terminate", sceGxmTerminate());
    PRINT("terminate again", sceGxmTerminate());
    PRINT("initialize after the terminate", initialize());
    if (!run_entry("after initializing again")) {
        test_exit();
        return 0;
    }
    PRINT("terminate the last time", sceGxmTerminate());
    test_exit();
    return 0;
}
