// Checks that a multisampled scene loads the depth of an earlier one, also with an empty stencil scene in between.
//
// Every surface is linear with a stride of 64, in USER_RW_UNCACHE memory. The scenes have 64 by 64 pixels. The color
// surface is A8B8G8R8 and starts as zeros. For each case:
// - a scene with 2x multisampling and force store on draws depth 0.25 over a DF32_S8 surface, and writes black
// - "after an empty stencil scene" only: a scene without multisampling and without draws has an S8 surface on the same
//   stencil memory, with force load on and force store off
// - "after an empty scene with other stencil" only: the same, but it loads an S8 surface in other memory
// - "after a draw with other stencil" only: the same with force store on and a black rectangle, with depth writes off
// - a scene with 2x multisampling draws a green rectangle with depth 0.5 where the loaded depth is less, and then a
//   black one with depth 0.125 the same way, both with depth writes off. It has a DF32 surface on the same depth
//   memory, with force load on, force store off and a background depth of 1.
// - "for another surface" only: that scene has no multisampling, and its own DF32 surface is in other memory. It loads
//   the first half of the samples.
// - "stored to another surface" only: the first scene draws depth 0.75. A second one like it draws 0.25, with a DF32
//   surface on the same depth memory and force load off as the one to load, and stores to a DF32 surface in other
//   memory. The last scene loads that one.
// "in the memory of multisampled stencil" is different. The first scene has 2x multisampling and stores an S8 surface
// on the depth memory. Then no scene has multisampling. One stores depth 0.25 to a DF32 surface on the same memory.
// The next one loads it, stores to a DF32 surface in other memory, and draws the two rectangles. The last one loads
// that surface and draws the same two rectangles over a color surface of zeros.
// "stencil in the memory of older depth" is different too. A scene without multisampling stores a DF32_S8 surface. One
// with 2x multisampling draws stencil 0x22 and stores it to an S8 surface on the depth memory. A scene without draws
// has an S8 surface on the first stencil memory. The last scene has 2x multisampling, loads the S8 surface on the
// depth memory, and draws a green rectangle where the stencil is 0x22.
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

typedef enum { NO_EMPTY_SCENE, SAME_STENCIL, OTHER_STENCIL, OTHER_STENCIL_DRAWN } empty_scene;
// What the surface in other memory is for
typedef enum { NOTHING, DRAW_LOADED, STORE } other_use;

static int store_depth(const SceGxmColorSurface *color, const SceGxmDepthStencilSurface *loaded,
                       const SceGxmDepthStencilSurface *surface, float depth) {
    const int error = render_begin_surface_load(multisampled_target, NULL, color, loaded, surface, SIZE, SIZE);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    render_rect(multisampled_program, 0, 0, SIZE, SIZE, depth, BLACK);
    return render_end_surface();
}

static int check_depth(const SceGxmColorSurface *color, SceGxmRenderTarget *drawn_target,
                       SceGxmFragmentProgram *drawn, const SceGxmDepthStencilSurface *loaded,
                       const SceGxmDepthStencilSurface *surface) {
    const int error = render_begin_surface_load(drawn_target, NULL, color, loaded, surface, SIZE, SIZE);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_GREATER);
    render_rect(drawn, 0, 0, SIZE, SIZE, 0.5f, GREEN);
    render_rect(drawn, 0, 0, SIZE, SIZE, 0.125f, BLACK);
    return render_end_surface();
}

static void print_green(const char *name, const volatile unsigned int *pixels) {
    int green = 0;
    for (int i = 0; i < SIZE * SIZE; i++)
        green += pixels[i] == GREEN;
    PRINTF(green, "%s: pixels with the stored depth", name);
}

static void run_case(const char *name, empty_scene empty, other_use other, volatile unsigned char *memory) {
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
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&other_depth, 1.0f);

    if (other == STORE) {
        sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
        sceGxmDepthStencilSurfaceSetForceStoreMode(&other_depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    }
    error = store_depth(&color, &both, &both, other == STORE ? 0.75f : 0.25f);
    if (error == 0 && other == STORE)
        error = store_depth(&color, &depth, &other_depth, 0.25f);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&other_depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
    sceGxmDepthStencilSurfaceSetForceLoadMode(&other_depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    if (error == 0 && empty != NO_EMPTY_SCENE) {
        const int drawn = empty == OTHER_STENCIL_DRAWN;
        sceGxmDepthStencilSurfaceSetForceStoreMode(&stencil, drawn ? SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED
                                                                   : SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
        error = render_begin_surface_load(target, NULL, drawn ? &single_color : NULL,
                                          empty == SAME_STENCIL ? &stencil : &other_stencil, &stencil, SIZE, SIZE);
        if (error == 0 && drawn) {
            sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
            sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
            render_rect(program, 0, 0, SIZE, SIZE, 0.75f, BLACK);
        }
        if (error == 0)
            error = render_end_surface();
    }
    if (error == 0 && other == DRAW_LOADED) {
        error = check_depth(&single_color, target, program, &depth, &other_depth);
    } else if (error == 0) {
        const SceGxmDepthStencilSurface *loaded = other == STORE ? &other_depth : &depth;
        error = check_depth(&color, multisampled_target, multisampled_program, loaded, loaded);
    }
    PRINTF(error, "%s: scenes", name);

    print_green(name, pixels);
}

static int init_depth(SceGxmDepthStencilSurface *surface, SceGxmDepthStencilFormat format, void *memory, int load) {
    const int stencil = format == SCE_GXM_DEPTH_STENCIL_FORMAT_S8;
    const int error = sceGxmDepthStencilSurfaceInit(surface, format, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE,
                                                    stencil ? NULL : memory, stencil ? memory : NULL);
    if (error < 0)
        return error;
    if (load)
        sceGxmDepthStencilSurfaceSetForceLoadMode(surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    else
        sceGxmDepthStencilSurfaceSetForceStoreMode(surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    sceGxmDepthStencilSurfaceSetBackgroundDepth(surface, 1.0f);
    return 0;
}

static void run_stencil_memory_case(const char *name, volatile unsigned char *memory) {
    volatile unsigned int *pixels = (volatile unsigned int *)memory;
    void *depth_memory = (void *)(memory + BLOCK_BYTES);
    void *other_memory = (void *)(memory + 3 * BLOCK_BYTES);
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface stencil, stored, loaded, other_stored, other_loaded;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                       SIZE, SIZE, (void *)pixels);
    if (error == 0)
        error = init_depth(&stencil, SCE_GXM_DEPTH_STENCIL_FORMAT_S8, depth_memory, 0);
    if (error == 0)
        error = init_depth(&stored, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, depth_memory, 0);
    if (error == 0)
        error = init_depth(&loaded, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, depth_memory, 1);
    if (error == 0)
        error = init_depth(&other_stored, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, other_memory, 0);
    if (error == 0)
        error = init_depth(&other_loaded, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, other_memory, 1);
    PRINTF(error, "%s: surfaces", name);
    if (error < 0)
        return;

    error = render_begin_surface(multisampled_target, NULL, NULL, &stencil, SIZE, SIZE);
    if (error == 0) {
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        render_rect(multisampled_program, 0, 0, SIZE, SIZE, 0.5f, BLACK);
        error = render_end_surface();
    }
    if (error == 0)
        error = render_begin_surface(target, NULL, NULL, &stored, SIZE, SIZE);
    if (error == 0) {
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        render_rect(program, 0, 0, SIZE, SIZE, 0.25f, BLACK);
        error = render_end_surface();
    }
    if (error == 0)
        error = check_depth(&color, target, program, &loaded, &other_stored);
    for (int i = 0; i < SIZE * SIZE; i++)
        pixels[i] = 0;
    if (error == 0)
        error = check_depth(&color, target, program, &other_loaded, &other_loaded);
    PRINTF(error, "%s: scenes", name);
    print_green(name, pixels);
}

static void run_kept_stencil_case(const char *name, volatile unsigned char *memory) {
    volatile unsigned int *pixels = (volatile unsigned int *)memory;
    void *depth_memory = (void *)(memory + BLOCK_BYTES);
    void *stencil_memory = (void *)(memory + 2 * BLOCK_BYTES);
    for (int i = 0; i < SIZE * SIZE; i++)
        pixels[i] = 0;
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface both, stored, loaded, empty;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                       SIZE, SIZE, SIZE, (void *)pixels);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&both, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, depth_memory, stencil_memory);
    if (error == 0)
        error = init_depth(&stored, SCE_GXM_DEPTH_STENCIL_FORMAT_S8, depth_memory, 0);
    if (error == 0)
        error = init_depth(&loaded, SCE_GXM_DEPTH_STENCIL_FORMAT_S8, depth_memory, 1);
    if (error == 0)
        error = init_depth(&empty, SCE_GXM_DEPTH_STENCIL_FORMAT_S8, stencil_memory, 1);
    PRINTF(error, "%s: surfaces", name);
    if (error < 0)
        return;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&both, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);

    error = render_begin_surface(target, NULL, NULL, &both, SIZE, SIZE);
    if (error == 0) {
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        render_rect(program, 0, 0, SIZE, SIZE, 0.25f, BLACK);
        error = render_end_surface();
    }
    if (error == 0)
        error = render_begin_surface(multisampled_target, NULL, NULL, &stored, SIZE, SIZE);
    if (error == 0) {
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetFrontStencilRef(render_context, 0x22);
        sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                                  SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
        render_rect(multisampled_program, 0, 0, SIZE, SIZE, 0.5f, BLACK);
        error = render_end_surface();
    }
    if (error == 0)
        error = render_begin_surface(target, NULL, NULL, &empty, SIZE, SIZE);
    if (error == 0)
        error = render_end_surface();
    if (error == 0)
        error = render_begin_surface(multisampled_target, NULL, &color, &loaded, SIZE, SIZE);
    if (error == 0) {
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetFrontStencilRef(render_context, 0x22);
        sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP,
                                  SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
        render_rect(multisampled_program, 0, 0, SIZE, SIZE, 0.5f, GREEN);
        error = render_end_surface();
    }
    PRINTF(error, "%s: scenes", name);
    int green = 0;
    for (int i = 0; i < SIZE * SIZE; i++)
        green += pixels[i] == GREEN;
    PRINTF(green, "%s: pixels with the stored stencil", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned char *memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 8 * CASE_BYTES, &error);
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

    run_case("right after", NO_EMPTY_SCENE, NOTHING, memory);
    run_case("after an empty stencil scene", SAME_STENCIL, NOTHING, memory + CASE_BYTES);
    run_case("after an empty scene with other stencil", OTHER_STENCIL, NOTHING, memory + 2 * CASE_BYTES);
    run_case("for another surface", NO_EMPTY_SCENE, DRAW_LOADED, memory + 3 * CASE_BYTES);
    run_case("stored to another surface", NO_EMPTY_SCENE, STORE, memory + 4 * CASE_BYTES);
    run_case("after a draw with other stencil", OTHER_STENCIL_DRAWN, NOTHING, memory + 5 * CASE_BYTES);
    run_stencil_memory_case("in the memory of multisampled stencil", memory + 6 * CASE_BYTES);
    run_kept_stencil_case("stencil in the memory of older depth", memory + 7 * CASE_BYTES);
    test_exit();
    return 0;
}
