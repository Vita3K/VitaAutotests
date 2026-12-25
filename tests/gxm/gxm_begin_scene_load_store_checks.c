// Which pairs of depth stencil surfaces to load and to store sceGxmBeginSceneEx takes. Nothing is drawn.
//
// The setup is render_init(), a render target of 64 by 64 pixels for one scene per frame without multisampling, and
// three 64 KiB USER_RW_UNCACHE blocks: one for a linear A8B8G8R8 color surface of 64 by 64 pixels, one for depth and
// one for stencil. Every depth stencil surface has its data at the start of the last two, force load and force store
// off, and the format, type and stride its name says. The disabled one is from
// sceGxmDepthStencilSurfaceInitDisabled().
//
// The test prints the result of each setup call. Then it begins a scene with each surface to load and each to store,
// and prints the result. A scene that began is ended and waited for with sceGxmFinish.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define BLOCK_SIZE (64 * 1024)
#define LINEAR SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR
#define TILED SCE_GXM_DEPTH_STENCIL_SURFACE_TILED

// vitasdk has a stub for it but no prototype
int sceGxmBeginSceneEx(SceGxmContext *context, unsigned int flags, const SceGxmRenderTarget *renderTarget,
                       const SceGxmValidRegion *validRegion, SceGxmSyncObject *vertexSyncObject,
                       SceGxmSyncObject *fragmentSyncObject, const SceGxmColorSurface *colorSurface,
                       const SceGxmDepthStencilSurface *loadDepthStencil,
                       const SceGxmDepthStencilSurface *storeDepthStencil);

static const struct {
    const char *name;
    SceGxmDepthStencilFormat format;
    SceGxmDepthStencilSurfaceType type;
    unsigned int stride;
} kinds[] = {
    { "S8D24", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, TILED, 64 },
    { "linear S8D24", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, LINEAR, 64 },
    { "S8D24 with stride 128", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, TILED, 128 },
    { "D16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16, TILED, 64 },
    { "DF32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, TILED, 64 },
    { "DF32M", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M, TILED, 64 },
    { "DF32_S8", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8, TILED, 64 },
    { "S8", SCE_GXM_DEPTH_STENCIL_FORMAT_S8, TILED, 64 },
    // Has no format
    { "disabled", 0, 0, 0 },
};
#define KIND_COUNT (int)(sizeof(kinds) / sizeof(kinds[0]))

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    void *blocks[3];
    for (int i = 0; i < 3; i++) {
        blocks[i] = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
        PRINTF(error, "allocate block %d", i);
        if (blocks[i] == NULL)
            test_exit();
    }
    SceGxmRenderTarget *target;
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    SceGxmColorSurface color;
    const int color_init = sceGxmColorSurfaceInit(
        &color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
        SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE, blocks[0]);
    PRINT("set up the color surface", color_init);
    if (created < 0 || color_init < 0)
        test_exit();

    static SceGxmDepthStencilSurface surfaces[KIND_COUNT];
    for (int i = 0; i < KIND_COUNT; i++) {
        error = kinds[i].stride == 0
            ? sceGxmDepthStencilSurfaceInitDisabled(&surfaces[i])
            : sceGxmDepthStencilSurfaceInit(&surfaces[i], kinds[i].format, kinds[i].type, kinds[i].stride, blocks[1],
                                            blocks[2]);
        PRINTF(error, "set up the surface %s", kinds[i].name);
        if (error < 0)
            test_exit();
    }

    for (int load = 0; load < KIND_COUNT; load++)
        for (int store = 0; store < KIND_COUNT; store++) {
            const int begin = sceGxmBeginSceneEx(render_context, 0, target, NULL, NULL, NULL, &color, &surfaces[load],
                                                 &surfaces[store]);
            PRINTF(begin, "load %s, store %s", kinds[load].name, kinds[store].name);
            if (begin < 0)
                continue;
            const int end = render_end_surface();
            if (end < 0)
                PRINTF(end, "load %s, store %s: end", kinds[load].name, kinds[store].name);
        }
    PRINT("destroy the render target", sceGxmDestroyRenderTarget(target));
    test_exit();
    return 0;
}
