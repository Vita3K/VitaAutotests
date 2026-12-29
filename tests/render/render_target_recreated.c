// Checks the draws of a scene whose render target was made after a smaller one was destroyed.
//
// The surfaces are 64 by 64 or 128 by 128 pixels, linear with a stride of 128, in USER_RW_UNCACHE memory. Each round
// makes a render target of 64 by 64 pixels, runs a scene of that size, destroys the render target, makes one of 128 by
// 128 pixels and runs a scene of that size on a surface at the same address. The GPU is done with each scene before the
// next step. A scene draws a rectangle over its whole surface. With a depth surface the depth test is LESS_EQUAL, depth
// writes are on, and a second rectangle with another color follows behind the first one. The cases:
// - "color": A8B8G8R8 surfaces without a depth stencil surface
// - "depth": DF32 surfaces that are stored to memory, without a color surface
// - "color, another scene" and "depth, another scene": the same with a scene on another A8B8G8R8 surface of 128 by 128
//   pixels before the small render target is destroyed
// A render target of 128 by 128 pixels that stays until the end draws to that surface, and once to the one of the
// "color" cases before their first round. The test runs 3 rounds of each case, with other values each time, and prints
// how many pixels in memory have the color or the depth of the first rectangle of the last scene.
#include <stdbool.h>

#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SMALL_SIZE 64u
#define LARGE_SIZE 128u
#define STRIDE LARGE_SIZE
#define PIXELS (STRIDE * LARGE_SIZE)
#define ROUNDS 3
#define FILL_WORD 0x5A5A5A5Au
#define FAR_COLOR 0xFFFFFFFFu

static const struct {
    const char *name;
    bool is_depth, has_other_scene;
} cases[] = {
    { "color", false, false },
    { "color, another scene", false, true },
    { "depth", true, false },
    { "depth, another scene", true, true },
};

#define CASE_COUNT (int)(sizeof(cases) / sizeof(cases[0]))

static SceGxmFragmentProgram *program;
static SceGxmRenderTarget *kept_target;
// The surface that no case reads
static volatile unsigned int *other_surface;

// Draws to a square surface at words. Returns the first error or 0.
static int run_scene(SceGxmRenderTarget *target, volatile unsigned int *words, unsigned int size, bool is_depth,
                     unsigned int color, float z) {
    SceGxmColorSurface surface;
    SceGxmDepthStencilSurface depth;
    int error;
    if (is_depth) {
        error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, STRIDE, (void *)words, NULL);
        if (error == 0)
            sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    } else {
        error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, size, size,
                                       STRIDE, (void *)words);
    }
    if (error < 0)
        return error;
    error = render_begin_surface(target, NULL, is_depth ? NULL : &surface, is_depth ? &depth : NULL, size, size);
    if (error < 0)
        return error;
    if (is_depth) {
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
    }
    render_rect(program, 0, 0, size, size, z, color);
    if (is_depth)
        render_rect(program, 0, 0, size, size, 0.875f, FAR_COLOR);
    return render_end_surface();
}

// Runs a scene with a render target of its own. Returns the first error or 0.
static int run_scene_with_new_target(volatile unsigned int *words, unsigned int size, bool is_depth, unsigned int color,
                                     float z, bool has_other_scene) {
    SceGxmRenderTarget *target;
    int error = render_create_target(size, size, &target);
    if (error < 0)
        return error;
    error = run_scene(target, words, size, is_depth, color, z);
    if (error == 0 && has_other_scene)
        error = run_scene(kept_target, other_surface, LARGE_SIZE, false, FAR_COLOR, 0.5f);
    const int destroyed = sceGxmDestroyRenderTarget(target);
    return error < 0 ? error : destroyed;
}

static void run_case(int index, volatile unsigned int *words) {
    const char *name = cases[index].name;
    const bool is_depth = cases[index].is_depth;
    for (unsigned int i = 0; i < PIXELS; i++)
        words[i] = FILL_WORD;

    int error = is_depth ? 0 : run_scene(kept_target, words, LARGE_SIZE, false, 0xFF0000FFu, 0.5f);
    for (int round = 0; round < ROUNDS && error == 0; round++) {
        const unsigned int color = 0xFFFF0000u + round;
        const float z = 0.25f / (1 << round);
        error =
            run_scene_with_new_target(words, SMALL_SIZE, is_depth, 0xFF00FF00u, 0.75f, cases[index].has_other_scene);
        if (error == 0)
            error = run_scene_with_new_target(words, LARGE_SIZE, is_depth, color, z, false);

        const unsigned int expected = is_depth ? 0x3E800000u - ((unsigned int)round << 23) : color;
        int count = 0;
        for (unsigned int i = 0; i < PIXELS; i++)
            count += words[i] == expected;
        PRINTF(count, "%s, round %d: pixels", name, round);
    }
    PRINTF(error, "%s: scenes", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned int *memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, (CASE_COUNT + 1) * PIXELS * 4, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(LARGE_SIZE, LARGE_SIZE, &kept_target);
    PRINT("create the render target that stays", created);
    program = render_color_program(NULL);
    PRINT("create the program", program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || program == NULL)
        test_exit();

    other_surface = memory + CASE_COUNT * PIXELS;
    for (int i = 0; i < CASE_COUNT; i++)
        run_case(i, memory + i * PIXELS);
    test_exit();
    return 0;
}
