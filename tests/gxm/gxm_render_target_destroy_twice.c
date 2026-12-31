// Destroys a render target twice. The second call has to fail and must not change anything, so libgxm holds as many
// render targets at once afterwards as it did before. An implementation that frees the render target twice may crash.
#include <psp2/gxm.h>

#include "test.h"

// libgxm holds less than these at once, which gxm_render_target_limits shows
#define MAX 64

static SceGxmRenderTarget *targets[MAX];

static int create(SceGxmRenderTarget **target) {
    const SceGxmRenderTargetParams params = {
        .width = 32,
        .height = 32,
        .scenesPerFrame = 1,
        .multisampleMode = SCE_GXM_MULTISAMPLE_NONE,
        .driverMemBlock = -1,
    };
    *target = NULL;
    return sceGxmCreateRenderTarget(&params, target);
}

// Creates render targets until that fails, destroys all of them again and returns how many there were
static int count_render_targets(const char *when) {
    int count = 0;
    while (count < MAX && create(&targets[count]) == 0 && targets[count] != NULL)
        count++;
    int failed = 0;
    for (int i = 0; i < count; i++)
        failed += sceGxmDestroyRenderTarget(targets[i]) != 0;
    PRINTF(count > 0 && count < MAX, "%s: some render targets at once, but not %d", when, MAX);
    PRINTF(failed, "%s: failed destroys", when);
    return count;
}

int main(void) {
    const SceGxmInitializeParams params = { .parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE };
    int error = sceGxmInitialize(&params);
    PRINT("initialize", error);
    if (error < 0)
        test_exit();
    const int before = count_render_targets("before");

    SceGxmRenderTarget *target;
    error = create(&target);
    PRINT("create one", error);
    if (error < 0)
        test_exit();
    PRINT("destroy it", sceGxmDestroyRenderTarget(target));
    PRINT("destroy it again", sceGxmDestroyRenderTarget(target));

    PRINT("as many at once as before", count_render_targets("after") == before);
    PRINT("terminate", sceGxmTerminate());
    test_exit();
    return 0;
}
