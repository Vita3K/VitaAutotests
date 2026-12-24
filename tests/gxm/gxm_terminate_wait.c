// Checks that terminate waits for the display queue's callbacks to finish. The display callback of
// entry 1 blocks on a semaphore until the test releases it, so the worker holds entry 1 in its
// callback and entry 2 queued behind it. Thread T adds both entries and calls sceGxmTerminate. The
// test polls T until it waits for the worker's thread end, then checks that the second callback
// didn't start and terminate didn't return. Then it signals the semaphore and prints what terminate
// returned after. The cases:
// - sceGxmInitialize with the display queue and four sync objects, one pair per entry
// - terminate and the second callback while the first one holds: neither is done
// - once the semaphore is signaled: the result of terminate, the callbacks finished when it
//   returned, and their order
// The sync objects stay undestroyed, since the entries use them until sceGxmTerminate returns and
// destroying them after it isn't what this tests.
#include <psp2/gxm.h>

#include "test.h"

#define PAIRS 4
#define SEMA_TIMEOUT_US (3 * TEST_WAIT_US)

static SceGxmSyncObject *syncs[PAIRS];
static SceUID release;
static SceUID worker; // The thread that runs the callbacks, set by the first one
static volatile int started[3], finished;
static volatile int order[2];

static volatile int add_result[2], terminate_result = -1, terminate_done, finished_at_return;

static void display_callback(const void *data) {
    const int entry = *(const int *)data;
    if (entry == 1)
        worker = sceKernelGetThreadId();
    order[finished] = entry;
    started[entry] = 1;
    if (entry == 1) {
        SceUInt timeout = SEMA_TIMEOUT_US;
        sceKernelWaitSema(release, 1, &timeout);
    }
    finished++;
}

static int terminator(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    for (int entry = 1; entry <= 2; entry++)
        add_result[entry - 1] = sceGxmDisplayQueueAddEntry(syncs[2 * entry - 2], syncs[2 * entry - 1], &entry);
    terminate_result = sceGxmTerminate();
    finished_at_return = finished;
    terminate_done = 1;
    return 0;
}

int main(void) {
    release = sceKernelCreateSema("release", 0, 0, 1, NULL);

    SceGxmInitializeParams init = { 0 };
    init.displayQueueMaxPendingCount = 3;
    init.displayQueueCallback = display_callback;
    init.displayQueueCallbackDataSize = sizeof(int);
    init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    PRINT("initialize libgxm", sceGxmInitialize(&init));
    int created = 0;
    for (int i = 0; i < PAIRS; i++)
        created |= sceGxmSyncObjectCreate(&syncs[i]);
    PRINT("create the sync objects", created);

    const SceUID thread = test_start_thread(terminator);
    TEST_WAIT_FOR(started[1]);
    PRINT("first callback started", started[1]);
    // Polls for one second at most, well under what the first callback waits for the semaphore
    for (int i = 0; i < 1000 && !test_in_wait(thread, WAIT_TYPE_THREAD_END, worker); i++)
        sceKernelDelayThread(1000);

    PRINT("add entry 1", add_result[0]);
    PRINT("add entry 2", add_result[1]);
    PRINT("terminate returned", terminate_done);
    PRINT("second callback started", started[2]);

    sceKernelSignalSema(release, 1);
    TEST_WAIT_FOR(terminate_done);
    PRINT("terminate returned now", terminate_done);
    PRINT("terminate", terminate_result);
    PRINT("terminate returned after both callbacks", finished_at_return == 2);
    PRINT("callbacks ran in queue order", order[0] == 1 && order[1] == 2);

    test_join_thread(thread);
    sceKernelDeleteSema(release);
    test_exit();
    return 0;
}
