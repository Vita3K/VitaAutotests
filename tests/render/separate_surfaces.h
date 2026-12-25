// Scenes that load from one depth stencil surface and can store to another one.
// All surfaces are linear with a stride of 64 samples, in USER_RW_UNCACHE memory that is new for each case. The scenes
// have 64 by 64 pixels, and 2x multisampling where a case says so. Each one is waited for. A scene that checks a
// surface loads it with force load on and force store off, and makes the pixels of a black A8B8G8R8 color surface green
// where the loaded depth is the expected one, at most 1 / 32 away. For that it draws a green rectangle where a depth
// that is 1 / 32 less than the expected one is less than the loaded one, then a black one with 1 / 32 more, both
// without depth writes. The left and the right half can have different depths.
// The tests print how many pixels are green in each half.
#pragma once

#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define HALF (SIZE / 2)
#define GREEN 0xFF00FF00u
#define BLACK 0xFF000000u
// Room for the depth of 64 by 128 samples
#define BLOCK_BYTES (SIZE * SIZE * 2 * 4)

enum { DEPTH_A, DEPTH_B, STENCIL_B, LOADED_STENCIL, COLOR, BLOCKS };

static SceGxmRenderTarget *targets[2];
static SceGxmFragmentProgram *programs[2];

static int init_depth(SceGxmDepthStencilSurface *surface, SceGxmDepthStencilFormat format, volatile void *depth,
                      volatile void *stencil) {
    return sceGxmDepthStencilSurfaceInit(surface, format, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, (void *)depth,
                                         (void *)stencil);
}

static int begin_scene(int multisampled, volatile unsigned char *memory, const SceGxmDepthStencilSurface *load,
                       const SceGxmDepthStencilSurface *store) {
    SceGxmColorSurface color;
    const int error = sceGxmColorSurfaceInit(
        &color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
        multisampled ? SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE : SCE_GXM_COLOR_SURFACE_SCALE_NONE,
        SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE, (void *)(memory + COLOR * BLOCK_BYTES));
    return error < 0 ? error
                     : render_begin_surface_load(targets[multisampled], NULL, &color, load, store, SIZE, SIZE);
}

static void draw(int multisampled, SceGxmDepthFunc func, SceGxmDepthWriteMode write, int half, float depth,
                 unsigned int color) {
    sceGxmSetFrontDepthFunc(render_context, func);
    sceGxmSetFrontDepthWriteEnable(render_context, write);
    render_rect(programs[multisampled], half * HALF, 0, (half + 1) * HALF, SIZE, depth, color);
}

// Makes the pixels of the half green where the depth is about this one, and all others black
static void draw_where_depth_is(int multisampled, int half, float depth) {
    draw(multisampled, SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_WRITE_DISABLED, half, depth, BLACK);
    draw(multisampled, SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_DEPTH_WRITE_DISABLED, half, depth - 1.0f / 32.0f, GREEN);
    draw(multisampled, SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_DEPTH_WRITE_DISABLED, half, depth + 1.0f / 32.0f, BLACK);
}

// Stores depth 0.25 to all of the surface
static int store_depth(int multisampled, volatile unsigned char *memory, SceGxmDepthStencilSurface *surface) {
    sceGxmDepthStencilSurfaceSetForceStoreMode(surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    const int error = begin_scene(multisampled, memory, surface, surface);
    if (error < 0)
        return error;
    for (int half = 0; half < 2; half++)
        draw(multisampled, SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_WRITE_ENABLED, half, 0.25f, BLACK);
    return render_end_surface();
}

static void print_green(const char *name, int error, const volatile unsigned char *memory) {
    PRINTF(error, "%s: scene", name);
    if (error < 0)
        return;
    const volatile unsigned int *pixels = (const volatile unsigned int *)(memory + COLOR * BLOCK_BYTES);
    int green[2] = { 0, 0 };
    for (int i = 0; i < SIZE * SIZE; i++)
        green[i % SIZE / HALF] += pixels[i] == GREEN;
    PRINTF(green[0], "%s: green pixels in the left half", name);
    PRINTF(green[1], "%s: green pixels in the right half", name);
}

static void check_depth(const char *name, int multisampled, volatile unsigned char *memory,
                        SceGxmDepthStencilSurface *surface, float left_depth, float right_depth) {
    sceGxmDepthStencilSurfaceSetForceStoreMode(surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
    sceGxmDepthStencilSurfaceSetForceLoadMode(surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    int error = begin_scene(multisampled, memory, surface, surface);
    if (error == 0) {
        draw_where_depth_is(multisampled, 0, left_depth);
        draw_where_depth_is(multisampled, 1, right_depth);
        error = render_end_surface();
    }
    print_green(name, error, memory);
}

// Sets up rendering and returns the memory for count cases of BLOCKS blocks. Ends the test after an error.
static volatile unsigned char *set_up(int count) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(SIZE, SIZE, &targets[0]);
    if (error == 0)
        error = render_create_target_multisample(SIZE, SIZE, SCE_GXM_MULTISAMPLE_2X, &targets[1]);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    programs[0] = render_color_program(NULL);
    programs[1] = render_color_program_multisample(NULL, SCE_GXM_MULTISAMPLE_2X, &error);
    PRINT("create the programs", programs[0] == NULL || programs[1] == NULL ? -1 : 0);
    volatile unsigned char *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, count * BLOCKS * BLOCK_BYTES, &error);
    PRINT("allocate the memory", error);
    if (programs[0] == NULL || programs[1] == NULL || memory == NULL)
        test_exit();

    return memory;
}
