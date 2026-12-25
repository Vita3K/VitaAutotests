// Checks that a multisampled scene loads the depth of an earlier one, also with an empty stencil scene in between.
//
// Every surface is linear with a stride of 64, in USER_RW_UNCACHE memory. The scenes have 64 by 64 pixels. The color
// surface is A8B8G8R8 and starts as zeros. For each case:
// - a scene with 2x multisampling and force store on draws depth 0.25 over a DF32_S8 surface, and writes black
// - "after an empty stencil scene" only: a scene without multisampling and without draws has an S8 surface on the same
//   stencil memory, with force load on and force store off
// - "after an empty scene with other stencil" only: the same, but it loads an S8 surface in other memory
// - a scene with 2x multisampling draws a green rectangle with depth 0.5 where the loaded depth is less, and then a
//   black one with depth 0.125 the same way, both with depth writes off. It has a DF32 surface on the same depth
//   memory, with force load on, force store off and a background depth of 1.
// - "for another surface" only: that scene has no multisampling, and its own DF32 surface is in other memory. It loads
//   the first half of the samples.
// The test prints how many pixels are green. There are none if the last scene starts with its background depth or 0.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
// Room for two samples of 4 bytes for each pixel
#define BLOCK_BYTES (SIZE * SIZE * 2 * 4)
// The color, the depth, the stencil and the other surface of a case
#define CASE_BYTES (4 * BLOCK_BYTES)
#define BLACK 0xFF000000u
#define GREEN 0xFF00FF00u

static SceGxmRenderTarget *target, *multisampled_target;
static SceGxmFragmentProgram *program, *multisampled_program;

typedef enum { NO_EMPTY_SCENE, SAME_STENCIL, OTHER_STENCIL } empty_scene;

static int store_depth(const SceGxmColorSurface *color, const SceGxmDepthStencilSurface *surface) {
    const int error = render_begin_surface(multisampled_target, NULL, color, surface, SIZE, SIZE);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    render_rect(multisampled_program, 0, 0, SIZE, SIZE, 0.25f, BLACK);
    return render_end_surface();
}

static int check_depth(const SceGxmColorSurface *color, const SceGxmDepthStencilSurface *loaded,
                       const SceGxmDepthStencilSurface *surface) {
    const int multisampled = loaded == surface;
    SceGxmFragmentProgram *drawn = multisampled ? multisampled_program : program;
    const int error = render_begin_surface_load(multisampled ? multisampled_target : target, NULL, color, loaded,
                                                surface, SIZE, SIZE);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_GREATER);
    render_rect(drawn, 0, 0, SIZE, SIZE, 0.5f, GREEN);
    render_rect(drawn, 0, 0, SIZE, SIZE, 0.125f, BLACK);
    return render_end_surface();
}

static void run_case(const char *name, empty_scene empty, int other_surface, volatile unsigned char *memory) {
    volatile unsigned int *pixels = (volatile unsigned int *)memory;
    void *depth_memory = (void *)(memory + BLOCK_BYTES);
    void *stencil_memory = (void *)(memory + 2 * BLOCK_BYTES);
    void *other_memory = (void *)(memory + 3 * BLOCK_BYTES);
    for (int i = 0; i < SIZE * SIZE; i++)
        pixels[i] = 0;

    SceGxmColorSurface color, single_color;
    SceGxmDepthStencilSurface both, stencil, other_stencil, depth, other_depth;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                       SIZE, SIZE, SIZE, (void *)pixels);
    if (error == 0)
        error = sceGxmColorSurfaceInit(&single_color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                       SIZE, SIZE, (void *)pixels);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&both, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, depth_memory, stencil_memory);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&stencil, SCE_GXM_DEPTH_STENCIL_FORMAT_S8,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, NULL, stencil_memory);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&other_stencil, SCE_GXM_DEPTH_STENCIL_FORMAT_S8,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, NULL, other_memory);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, depth_memory, NULL);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&other_depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, other_memory, NULL);
    PRINTF(error, "%s: surfaces", name);
    if (error < 0)
        return;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&both, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    sceGxmDepthStencilSurfaceSetForceLoadMode(&stencil, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    sceGxmDepthStencilSurfaceSetForceLoadMode(&other_stencil, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth, 1.0f);

    error = store_depth(&color, &both);
    if (error == 0 && empty != NO_EMPTY_SCENE) {
        error = render_begin_surface_load(target, NULL, NULL, empty == OTHER_STENCIL ? &other_stencil : &stencil,
                                          &stencil, SIZE, SIZE);
        if (error == 0)
            error = render_end_surface();
    }
    if (error == 0)
        error = other_surface ? check_depth(&single_color, &depth, &other_depth) : check_depth(&color, &depth, &depth);
    PRINTF(error, "%s: scenes", name);

    int green = 0;
    for (int i = 0; i < SIZE * SIZE; i++)
        green += pixels[i] == GREEN;
    PRINTF(green, "%s: pixels with the stored depth", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned char *memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 4 * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    int created = render_create_target(SIZE, SIZE, &target);
    if (created == 0)
        created = render_create_target_multisample(SIZE, SIZE, SCE_GXM_MULTISAMPLE_2X, &multisampled_target);
    PRINT("create the render targets", created);
    program = render_color_program(NULL);
    multisampled_program = render_color_program_multisample(NULL, SCE_GXM_MULTISAMPLE_2X, &error);
    PRINT("create the programs", program == NULL || multisampled_program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || program == NULL || multisampled_program == NULL)
        test_exit();

    run_case("right after", NO_EMPTY_SCENE, 0, memory);
    run_case("after an empty stencil scene", SAME_STENCIL, 0, memory + CASE_BYTES);
    run_case("after an empty scene with other stencil", OTHER_STENCIL, 0, memory + 2 * CASE_BYTES);
    run_case("for another surface", NO_EMPTY_SCENE, 1, memory + 3 * CASE_BYTES);
    test_exit();
    return 0;
}
