// Sync objects that an app doesn't destroy before sceGxmTerminate. libgxm holds less than 64 of them at once, which
// gxm_sync_objects shows, so 16 new ones in each of six rounds only work when sceGxmTerminate also ends the old ones.
#include <psp2/gxm.h>

#include "test.h"

#define ROUNDS 6
#define COUNT 16

static void display_callback(const void *data) {
    (void)data;
}

int main(void) {
    const SceGxmInitializeParams params = {
        .displayQueueMaxPendingCount = 2,
        .displayQueueCallback = display_callback,
        .displayQueueCallbackDataSize = 4,
        .parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE,
    };
    for (int round = 1; round <= ROUNDS; round++) {
        int error = sceGxmInitialize(&params);
        PRINTF(error, "round %d: initialize", round);
        if (error < 0)
            test_exit();

        int created = 0;
        while (created < COUNT) {
            SceGxmSyncObject *object = NULL;
            error = sceGxmSyncObjectCreate(&object);
            if (error != 0 || object == NULL)
                break;
            created++;
        }
        PRINTF(created, "round %d: sync objects", round);
        if (created < COUNT)
            PRINTF(error, "round %d: the error of the next one", round);

        error = sceGxmTerminate();
        PRINTF(error, "round %d: terminate", round);
        if (error < 0)
            test_exit();
    }

    test_exit();
    return 0;
}
