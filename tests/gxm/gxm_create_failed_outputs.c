// What the output of sceGxmCreateRenderTarget and sceGxmSyncObjectCreate holds after the call failed. One render target
// too many gives NULL, one sync object too many and a wrong parameter leave it as it was. gxm_render_target_limits and
// gxm_sync_objects have more about the limits.
#include <psp2/gxm.h>

#include "test.h"

#define MAX 128
// What the output holds before each call
#define BEFORE ((void *)0x11111111)

static void display_callback(const void *data) {
    (void)data;
}

static void report(const char *name, int error, const void *output) {
    PRINTF(error, "%s", name);
    PRINTF(output, "%s: the output", name);
}

static int create_render_target(unsigned int width, SceGxmRenderTarget **target) {
    const SceGxmRenderTargetParams params = {
        .width = width,
        .height = 32,
        .scenesPerFrame = 1,
        .multisampleMode = SCE_GXM_MULTISAMPLE_NONE,
        .driverMemBlock = -1,
    };
    return sceGxmCreateRenderTarget(&params, target);
}

static void too_many_render_targets(void) {
    static SceGxmRenderTarget *targets[MAX];
    int count;
    for (count = 0; count < MAX; count++) {
        targets[count] = BEFORE;
        const int error = create_render_target(32, &targets[count]);
        if (error != 0 || targets[count] == NULL || targets[count] == BEFORE) {
            report("one render target too many", error, targets[count]);
            break;
        }
    }
    int destroyed = 0;
    for (int i = 0; i < count; i++)
        destroyed += sceGxmDestroyRenderTarget(targets[i]) == 0;
    PRINT("all render targets are destroyed", destroyed == count);
}

static void too_many_sync_objects(void) {
    static SceGxmSyncObject *objects[MAX];
    int count;
    for (count = 0; count < MAX; count++) {
        objects[count] = BEFORE;
        const int error = sceGxmSyncObjectCreate(&objects[count]);
        if (error != 0 || objects[count] == NULL || objects[count] == BEFORE) {
            report("one sync object too many", error, objects[count]);
            break;
        }
    }
    int destroyed = 0;
    for (int i = 0; i < count; i++)
        destroyed += sceGxmSyncObjectDestroy(objects[i]) == 0;
    PRINT("all sync objects are destroyed", destroyed == count);
}

int main(void) {
    const SceGxmInitializeParams params = {
        .displayQueueMaxPendingCount = 2,
        .displayQueueCallback = display_callback,
        .displayQueueCallbackDataSize = 4,
        .parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE,
    };
    int error = sceGxmInitialize(&params);
    PRINT("initialize libgxm", error);
    if (error < 0)
        test_exit();

    too_many_render_targets();
    too_many_sync_objects();

    SceGxmRenderTarget *target = BEFORE;
    error = create_render_target(0, &target);
    report("a render target with a width of 0", error, target);

    test_exit();
    return 0;
}
