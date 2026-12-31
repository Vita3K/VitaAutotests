// Destroys a sync object twice. The second call has to fail and must not change anything, so libgxm holds as many sync
// objects at once afterwards as it did before. An implementation that frees the object twice may crash.
#include <psp2/gxm.h>

#include "test.h"

// libgxm holds less than these at once, which gxm_sync_objects shows
#define MAX 64

static SceGxmSyncObject *objects[MAX];

static void display_callback(const void *data) {
    (void)data;
}

// Creates sync objects until that fails, destroys all of them again and returns how many there were
static int count_sync_objects(const char *when) {
    int count = 0;
    while (count < MAX) {
        objects[count] = NULL;
        if (sceGxmSyncObjectCreate(&objects[count]) != 0 || objects[count] == NULL)
            break;
        count++;
    }
    int failed = 0;
    for (int i = 0; i < count; i++)
        failed += sceGxmSyncObjectDestroy(objects[i]) != 0;
    PRINTF(count > 0 && count < MAX, "%s: some sync objects at once, but not %d", when, MAX);
    PRINTF(failed, "%s: failed destroys", when);
    return count;
}

int main(void) {
    const SceGxmInitializeParams params = {
        .displayQueueMaxPendingCount = 2,
        .displayQueueCallback = display_callback,
        .displayQueueCallbackDataSize = 4,
        .parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE,
    };
    int error = sceGxmInitialize(&params);
    PRINT("initialize", error);
    if (error < 0)
        test_exit();
    const int before = count_sync_objects("before");

    SceGxmSyncObject *object = NULL;
    error = sceGxmSyncObjectCreate(&object);
    PRINT("create one", error);
    if (error < 0)
        test_exit();
    PRINT("destroy it", sceGxmSyncObjectDestroy(object));
    PRINT("destroy it again", sceGxmSyncObjectDestroy(object));

    PRINT("as many at once as before", count_sync_objects("after") == before);
    PRINT("terminate", sceGxmTerminate());
    test_exit();
    return 0;
}
