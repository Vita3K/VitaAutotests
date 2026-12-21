// What sceGxmBeginScene, sceGxmMidSceneFlush and sceGxmEndScene return on a deferred context, outside
// a command list and inside one, and what sceGxmBeginCommandList and sceGxmEndCommandList return on
// the immediate context. The deferred context is made with sceGxmCreateDeferredContext with host
// memory of SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE and callbacks that hand out no memory, and before
// each command list it gets 64 KiB VDM, vertex and fragment buffers from one 192 KiB USER_RW_UNCACHE
// block mapped with READ and WRITE. The scene calls take a 64 by 64 render target and a linear
// A8B8G8R8 color surface of 64 by 64 pixels with a stride of 64 in a 16 KiB USER_RW_UNCACHE block,
// with no sync objects, no depth stencil surface and no notifications. The cases, in order, each
// printing the result of every call:
// - outside a command list: sceGxmBeginScene, sceGxmMidSceneFlush and sceGxmEndScene on the
//   deferred context
// - inside a command list: sceGxmBeginCommandList on the deferred context, then the same three calls,
//   then sceGxmEndCommandList
// - sceGxmBeginCommandList and sceGxmEndCommandList on the immediate context, with no scene
// - a scene on the immediate context: sceGxmBeginScene there, then sceGxmBeginScene on the deferred
//   context outside a command list, then sceGxmEndScene on the immediate context, and sceGxmFinish there
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define KIB 0x400
#define RING_SIZE (64 * KIB)

int sceGxmSetDeferredContextVdmBuffer(SceGxmContext *context, void *mem, unsigned int size);
int sceGxmSetDeferredContextVertexBuffer(SceGxmContext *context, void *mem, unsigned int size);
int sceGxmSetDeferredContextFragmentBuffer(SceGxmContext *context, void *mem, unsigned int size);

static char deferred_host_mem[SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE] __attribute__((aligned(16)));
static SceGxmContext *deferred;
static char *rings;
static SceGxmRenderTarget *target;
static SceGxmColorSurface surface;

static void *no_memory(void *args, SceSize requested, SceSize *size) {
    (void)args;
    (void)requested;
    *size = 0;
    return NULL;
}

static int begin_scene(SceGxmContext *context) {
    return sceGxmBeginScene(context, 0, target, NULL, NULL, NULL, &surface, NULL);
}

static void scene_calls(const char *where) {
    PRINTF(begin_scene(deferred), "%s: begin scene", where);
    PRINTF(sceGxmMidSceneFlush(deferred, 0, NULL, NULL), "%s: mid scene flush", where);
    PRINTF(sceGxmEndScene(deferred, NULL, NULL), "%s: end scene", where);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    rings = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 3 * RING_SIZE, &error);
    PRINT("allocate the ring memory", error);
    void *color = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 16 * KIB, &error);
    PRINT("allocate the color memory", error);
    if (rings == NULL || color == NULL)
        test_exit();
    PRINT("create the render target", render_create_target(SIZE, SIZE, &target));
    PRINT("set up the color surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                 SIZE, color));

    SceGxmDeferredContextParams params = { 0 };
    params.hostMem = deferred_host_mem;
    params.hostMemSize = sizeof(deferred_host_mem);
    params.vdmCallback = no_memory;
    params.vertexCallback = no_memory;
    params.fragmentCallback = no_memory;
    const int created = sceGxmCreateDeferredContext(&params, &deferred);
    PRINT("create the deferred context", created);
    if (created < 0)
        test_exit();

    scene_calls("outside a command list");

    int buffers = sceGxmSetDeferredContextVdmBuffer(deferred, rings, RING_SIZE);
    buffers |= sceGxmSetDeferredContextVertexBuffer(deferred, rings + RING_SIZE, RING_SIZE);
    buffers |= sceGxmSetDeferredContextFragmentBuffer(deferred, rings + 2 * RING_SIZE, RING_SIZE);
    PRINT("inside a command list: set the buffers", buffers);
    PRINT("inside a command list: begin the command list", sceGxmBeginCommandList(deferred));
    scene_calls("inside a command list");
    SceGxmCommandList list;
    PRINT("inside a command list: end the command list", sceGxmEndCommandList(deferred, &list));

    PRINT("immediate context: begin a command list", sceGxmBeginCommandList(render_context));
    PRINT("immediate context: end a command list", sceGxmEndCommandList(render_context, &list));

    PRINT("immediate scene: begin scene on the immediate context", begin_scene(render_context));
    PRINT("immediate scene: begin scene on the deferred context", begin_scene(deferred));
    PRINT("immediate scene: end scene on the immediate context", sceGxmEndScene(render_context, NULL, NULL));
    sceGxmFinish(render_context);

    PRINT("destroy the deferred context", sceGxmDestroyDeferredContext(deferred));
    test_exit();
    return 0;
}
