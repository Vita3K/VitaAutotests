// Which error sceGxmBeginScene gives for the bad arguments below, which check wins when a call fails
// two, what it gives while a scene is open on the same context and on a second context, and what
// sceGxmEndScene gives with no scene open and with a NULL context. Nothing is drawn.
//
// The setup is render_init(), two render targets of 64 by 64 pixels with one scene per frame and
// no multisampling, a 64 KiB USER_RW_UNCACHE block from render_surface_memory() for the color
// surfaces and one for the depth stencil surfaces, and a sync object from sceGxmSyncObjectCreate.
// All color surfaces are linear A8B8G8R8 with a stride equal to their width, and all depth stencil
// surfaces are tiled S8D24. They are at the base of their block, except a second 64 by 64 color
// surface and a second depth stencil surface with a stride of 64, which are 32 KiB in. The valid
// call is on the context of render_init() with flags 0, the first render target, a NULL valid
// region, NULL sync objects, the 64 by 64 color surface at the base and the depth stencil surface
// with a stride of 64 at the base. Each case changes that as its label says. A failure of the setup
// ends the test.
//
// It prints the result of each setup step, then the result of each sceGxmBeginScene call. When one
// returns 0 it also prints the result of the sceGxmEndScene that follows, under the same label with
// ", end the scene" added, and waits for the GPU with sceGxmFinish. A region is written as
// (xMax, yMax). The cases, in order:
// - the valid call, a NULL context, a NULL render target, no color surface, no color and no depth
//   stencil surface, and no color surface with the depth stencil surface of stride 32
// - flags 0x10, 0x80000000 and 0xFFFFFFF0, and flags 0x1, 0x2, 0x4, 0x8 and 0xF
// - color surfaces of 128 by 128, 128 by 64, 64 by 128, 32 by 64 and 64 by 32, and of 32 by 32
//   with the region (31, 31)
// - the depth stencil surface with a stride of 32, alone and with the regions (31, 63) and (32, 63)
// - the regions (63, 63), (31, 31), (0, 0), (64, 63) and (63, 64). The region struct has no minimum
//   fields, so no region can have a maximum below its minimum.
// - the sync object as the vertex sync object, and as the fragment sync object
// - two bad arguments at once: a NULL context with flags 0x10, flags 0x10 with a NULL render
//   target, a NULL render target with no color and no depth stencil surface, and the sync object as
//   the vertex sync object with the region (64, 63)
// - sceGxmEndScene with no scene open and with a NULL context
// Then it makes a second context like the one of render_init(), with its own memory, and begins a
// scene with the valid call that stays open. While it is open: the valid call again, with a NULL
// render target, with flags 0x10, with the sync object as the vertex sync object, with no color
// and no depth stencil surface, and with the region (64, 63), then the valid call on the second
// context, and on it with the region (64, 63) and with no color and no depth stencil surface, then
// the second context with the second render target, and with the second render target and the
// second surfaces, then sceGxmEndScene on the second context and with a NULL context. Then the end
// of the open scene, sceGxmFinish, sceGxmEndScene again, and the valid call on the second context.
// Then the second context is destroyed and its memory unmapped, and the sync object and both render
// targets are destroyed.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define KIB 0x400
#define MIB 0x100000

#define SIZE 64
#define SURFACE_BLOCK_SIZE (64 * KIB)
#define RINGS_SIZE (4 * MIB)
#define HOST_SIZE SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE
#define USSE_SIZE SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE

typedef struct scene {
    SceGxmContext *context;
    unsigned int flags;
    SceGxmRenderTarget *target;
    const SceGxmValidRegion *region;
    SceGxmSyncObject *vertex_sync;
    SceGxmSyncObject *fragment_sync;
    const SceGxmColorSurface *color;
    const SceGxmDepthStencilSurface *depth;
} scene;

static SceGxmRenderTarget *target, *target_2;
static void *color_mem, *depth_mem;
static SceGxmColorSurface color, color_128x128, color_128x64, color_64x128, color_32x64, color_64x32,
    color_32x32, color_2;
static SceGxmDepthStencilSurface depth, depth_32, depth_2;
static SceGxmSyncObject *sync;

// The second context and its memory
static char second_host[HOST_SIZE] __attribute__((aligned(16)));
static SceUID rings_block, usse_block;
static char *rings_base, *usse_base;
static unsigned int usse_offset;
static SceGxmContext *second;

static void setup(const char *what, int result) {
    PRINT(what, result);
    if (result < 0)
        test_exit();
}

static scene valid(void) {
    const scene s = { render_context, 0, target, NULL, NULL, NULL, &color, &depth };
    return s;
}

// Begins the scene, and ends it and waits for the GPU when it began
static void begin(const char *what, const scene *s) {
    const int result = sceGxmBeginScene(s->context, s->flags, s->target, s->region, s->vertex_sync,
                                        s->fragment_sync, s->color, s->depth);
    PRINT(what, result);
    if (result == 0) {
        PRINTF(sceGxmEndScene(s->context, NULL, NULL), "%s, end the scene", what);
        sceGxmFinish(s->context);
    }
}

static int color_init(SceGxmColorSurface *surface, unsigned int width, unsigned int height,
                      unsigned int offset) {
    return sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                  SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width,
                                  height, width, (char *)color_mem + offset);
}

static int depth_init(SceGxmDepthStencilSurface *surface, unsigned int stride, unsigned int offset) {
    return sceGxmDepthStencilSurfaceInit(surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                         SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, stride,
                                         (char *)depth_mem + offset, NULL);
}

static char *alloc(SceUID *uid, SceSize size) {
    *uid = sceKernelAllocMemBlock("gxm begin scene", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size, NULL);
    void *base = NULL;
    if (*uid >= 0)
        sceKernelGetMemBlockBase(*uid, &base);
    return base;
}

// The second context, with the default ring buffer sizes: the VDM ring buffer at the base of a
// 4 MiB block mapped with READ, the fragment ring buffer 256 KiB in and the vertex ring buffer
// 1 MiB in, and the fragment USSE ring buffer in a block of its own
static void make_second_context(void) {
    rings_base = alloc(&rings_block, RINGS_SIZE);
    setup("allocate the ring buffers of the second context", test_created(rings_block));
    setup("map them", sceGxmMapMemory(rings_base, RINGS_SIZE, SCE_GXM_MEMORY_ATTRIB_READ));
    usse_base = alloc(&usse_block, USSE_SIZE);
    setup("allocate the fragment USSE ring buffer of the second context", test_created(usse_block));
    setup("map it", sceGxmMapFragmentUsseMemory(usse_base, USSE_SIZE, &usse_offset));
    SceGxmContextParams params = { 0 };
    params.hostMem = second_host;
    params.hostMemSize = HOST_SIZE;
    params.vdmRingBufferMem = rings_base;
    params.vdmRingBufferMemSize = SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE;
    params.fragmentRingBufferMem = rings_base + 256 * KIB;
    params.fragmentRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE;
    params.vertexRingBufferMem = rings_base + MIB;
    params.vertexRingBufferMemSize = SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE;
    params.fragmentUsseRingBufferMem = usse_base;
    params.fragmentUsseRingBufferMemSize = USSE_SIZE;
    params.fragmentUsseRingBufferOffset = usse_offset;
    setup("create the second context", sceGxmCreateContext(&params, &second));
}

static void destroy_second_context(void) {
    PRINT("destroy the second context", sceGxmDestroyContext(second));
    PRINT("unmap its fragment USSE ring buffer", sceGxmUnmapFragmentUsseMemory(usse_base));
    PRINT("unmap its ring buffers", sceGxmUnmapMemory(rings_base));
    sceKernelFreeMemBlock(usse_block);
    sceKernelFreeMemBlock(rings_block);
}

static void basic_cases(void) {
    scene s = valid();
    begin("the valid call", &s);
    s.context = NULL;
    begin("a NULL context", &s);
    s = valid();
    s.target = NULL;
    begin("a NULL render target", &s);
    s = valid();
    s.color = NULL;
    begin("no color surface", &s);
    s.depth = NULL;
    begin("no color and no depth stencil surface", &s);
    s.depth = &depth_32;
    begin("no color surface and a depth stride of 32", &s);
}

static void flag_cases(void) {
    static const unsigned int flags[] = { 0x10, 0x80000000, 0xFFFFFFF0, 0x1, 0x2, 0x4, 0x8, 0xF };
    for (unsigned int i = 0; i < sizeof(flags) / sizeof(flags[0]); i++) {
        scene s = valid();
        s.flags = flags[i];
        char label[32];
        sceClibSnprintf(label, sizeof(label), "flags 0x%X", flags[i]);
        begin(label, &s);
    }
}

static void surface_cases(void) {
    static const SceGxmValidRegion r31_31 = { 31, 31 }, r31_63 = { 31, 63 }, r32_63 = { 32, 63 };
    scene s = valid();
    s.color = &color_128x128;
    begin("a color surface of 128 by 128", &s);
    s.color = &color_128x64;
    begin("a color surface of 128 by 64", &s);
    s.color = &color_64x128;
    begin("a color surface of 64 by 128", &s);
    s.color = &color_32x64;
    begin("a color surface of 32 by 64", &s);
    s.color = &color_64x32;
    begin("a color surface of 64 by 32", &s);
    s.color = &color_32x32;
    s.region = &r31_31;
    begin("a color surface of 32 by 32 with the region (31, 31)", &s);
    s = valid();
    s.depth = &depth_32;
    begin("a depth stride of 32", &s);
    s.region = &r31_63;
    begin("a depth stride of 32 with the region (31, 63)", &s);
    s.region = &r32_63;
    begin("a depth stride of 32 with the region (32, 63)", &s);
}

static void region_cases(void) {
    static const SceGxmValidRegion regions[] = { { 63, 63 }, { 31, 31 }, { 0, 0 }, { 64, 63 }, { 63, 64 } };
    for (unsigned int i = 0; i < sizeof(regions) / sizeof(regions[0]); i++) {
        scene s = valid();
        s.region = &regions[i];
        char label[40];
        sceClibSnprintf(label, sizeof(label), "the region (%u, %u)", (unsigned)regions[i].xMax,
                        (unsigned)regions[i].yMax);
        begin(label, &s);
    }
}

static void sync_cases(void) {
    scene s = valid();
    s.vertex_sync = sync;
    begin("the sync object as the vertex sync object", &s);
    s = valid();
    s.fragment_sync = sync;
    begin("the sync object as the fragment sync object", &s);
}

static void order_cases(void) {
    static const SceGxmValidRegion r64_63 = { 64, 63 };
    scene s = valid();
    s.context = NULL;
    s.flags = 0x10;
    begin("a NULL context with flags 0x10", &s);
    s = valid();
    s.flags = 0x10;
    s.target = NULL;
    begin("flags 0x10 with a NULL render target", &s);
    s = valid();
    s.target = NULL;
    s.color = NULL;
    s.depth = NULL;
    begin("a NULL render target with no color and no depth stencil surface", &s);
    s = valid();
    s.vertex_sync = sync;
    s.region = &r64_63;
    begin("the sync object as the vertex sync object with the region (64, 63)", &s);
}

static void open_scene_cases(void) {
    static const SceGxmValidRegion r64_63 = { 64, 63 };
    scene s = valid();
    setup("begin a scene that stays open",
          sceGxmBeginScene(s.context, s.flags, s.target, s.region, NULL, NULL, s.color, s.depth));
    begin("while open: the valid call", &s);
    s.target = NULL;
    begin("while open: a NULL render target", &s);
    s = valid();
    s.flags = 0x10;
    begin("while open: flags 0x10", &s);
    s = valid();
    s.vertex_sync = sync;
    begin("while open: the sync object as the vertex sync object", &s);
    s = valid();
    s.color = NULL;
    s.depth = NULL;
    begin("while open: no color and no depth stencil surface", &s);
    s = valid();
    s.region = &r64_63;
    begin("while open: the region (64, 63)", &s);

    s = valid();
    s.context = second;
    begin("while open: the valid call on the second context", &s);
    s.region = &r64_63;
    begin("while open: the second context with the region (64, 63)", &s);
    s.region = NULL;
    s.color = NULL;
    s.depth = NULL;
    begin("while open: the second context with no color and no depth stencil surface", &s);
    s = valid();
    s.context = second;
    s.target = target_2;
    begin("while open: the second context with the second render target", &s);
    s.color = &color_2;
    s.depth = &depth_2;
    begin("while open: the second context with the second render target and surfaces", &s);
    PRINT("while open: end on the second context", sceGxmEndScene(second, NULL, NULL));
    PRINT("while open: end with a NULL context", sceGxmEndScene(NULL, NULL, NULL));

    PRINT("end the open scene", sceGxmEndScene(render_context, NULL, NULL));
    sceGxmFinish(render_context);
    PRINT("end it again", sceGxmEndScene(render_context, NULL, NULL));
    s = valid();
    s.context = second;
    begin("the valid call on the second context after the end", &s);
}

int main(void) {
    if (render_init() < 0)
        test_exit();
    int error;
    color_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SURFACE_BLOCK_SIZE, &error);
    setup("allocate the color memory", error);
    depth_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SURFACE_BLOCK_SIZE, &error);
    setup("allocate the depth memory", error);
    setup("create the render target", render_create_target(SIZE, SIZE, &target));
    setup("create the second render target", render_create_target(SIZE, SIZE, &target_2));
    setup("set up the 64 by 64 color surface", color_init(&color, 64, 64, 0));
    setup("set up the 128 by 128 color surface", color_init(&color_128x128, 128, 128, 0));
    setup("set up the 128 by 64 color surface", color_init(&color_128x64, 128, 64, 0));
    setup("set up the 64 by 128 color surface", color_init(&color_64x128, 64, 128, 0));
    setup("set up the 32 by 64 color surface", color_init(&color_32x64, 32, 64, 0));
    setup("set up the 64 by 32 color surface", color_init(&color_64x32, 64, 32, 0));
    setup("set up the 32 by 32 color surface", color_init(&color_32x32, 32, 32, 0));
    setup("set up the second 64 by 64 color surface", color_init(&color_2, 64, 64, 32 * KIB));
    setup("set up the depth stencil surface with a stride of 64", depth_init(&depth, 64, 0));
    setup("set up the depth stencil surface with a stride of 32", depth_init(&depth_32, 32, 0));
    setup("set up the second depth stencil surface", depth_init(&depth_2, 64, 32 * KIB));
    setup("create the sync object", sceGxmSyncObjectCreate(&sync));

    basic_cases();
    flag_cases();
    surface_cases();
    region_cases();
    sync_cases();
    order_cases();
    PRINT("end with no scene open", sceGxmEndScene(render_context, NULL, NULL));
    PRINT("end with a NULL context", sceGxmEndScene(NULL, NULL, NULL));

    make_second_context();
    open_scene_cases();
    destroy_second_context();

    PRINT("destroy the sync object", sceGxmSyncObjectDestroy(sync));
    PRINT("destroy the render target", sceGxmDestroyRenderTarget(target));
    PRINT("destroy the second render target", sceGxmDestroyRenderTarget(target_2));
    test_exit();
    return 0;
}
