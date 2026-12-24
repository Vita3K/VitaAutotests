// What the depth bias tests share: scenes of 64 by 64 pixels on a linear A8B8G8R8 surface with a tiled depth surface
// that is never loaded or stored. Each scene draws over a blue rectangle with the depth test LESS, in green.
#pragma once

#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define BLACK 0xFF000000u
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u
// Every 4th pixel is printed, so an edge can be 1 pixel off
#define SAMPLES (SIZE / 4)

static volatile unsigned int *pixels;
static void *depth_memory;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

static void bias_setup(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, PIXELS * 4, &error);
    PRINT("allocate the color memory", error);
    depth_memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, PIXELS * 4, &error);
    PRINT("allocate the depth memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("make the color program", error);
    if (pixels == NULL || depth_memory == NULL || created < 0 || program == NULL)
        test_exit();
}

static void bias_set_depth(SceGxmDepthFunc func, SceGxmDepthWriteMode write) {
    sceGxmSetFrontDepthFunc(render_context, func);
    sceGxmSetBackDepthFunc(render_context, func);
    sceGxmSetFrontDepthWriteEnable(render_context, write);
    sceGxmSetBackDepthWriteEnable(render_context, write);
}

static int bias_begin(SceGxmDepthStencilFormat format) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    for (unsigned int i = 0; i < PIXELS; i++)
        pixels[i] = BLACK;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                       SIZE, (void *)pixels);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&depth, format, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, SIZE, depth_memory,
                                              NULL);
    if (error < 0)
        return error;
    return render_begin_surface(target, NULL, &color, &depth, SIZE, SIZE);
}

// Draws a triangle over the whole surface with the biases given, over a rectangle at depth 0.5. Its depth is 0.5 in
// the middle of row and column 32 and changes by dx / 1024 a pixel to the right and dy / 1024 a pixel down.
// backwards gives its vertices in the other order. Prints which pixels of row 32 pass, or of column 32 for a slope
// that only goes down, # for one that passes.
static void bias_run_slope(const char *name, float dx, float dy, int front, int back, SceGxmTwoSidedMode sides,
                           int backwards) {
    static const float corners[3][2] = { { 0, 0 }, { 2 * SIZE, 0 }, { 0, 2 * SIZE } };
    // The edge is between two pixels along the line that is read
    const float center_x = dx == 0 ? 32.5f : 32, center_y = dx == 0 ? 32 : 32.5f;
    render_color_vertex vertices[3];
    for (int i = 0; i < 3; i++) {
        const float x = corners[backwards ? 2 - i : i][0], y = corners[backwards ? 2 - i : i][1];
        vertices[i] = (render_color_vertex){ x, y, 0.5f + (dx * (x - center_x) + dy * (y - center_y)) / 1024, GREEN };
    }
    int error = bias_begin(SCE_GXM_DEPTH_STENCIL_FORMAT_DF32);
    if (error == 0) {
        bias_set_depth(SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_WRITE_ENABLED);
        render_rect(program, 0, 0, SIZE, SIZE, 0.5f, BLUE);
        bias_set_depth(SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_DEPTH_WRITE_DISABLED);
        sceGxmSetTwoSidedEnable(render_context, sides);
        sceGxmSetFrontDepthBias(render_context, front, 0);
        sceGxmSetBackDepthBias(render_context, back, 0);
        render_colored(program, SCE_GXM_PRIMITIVE_TRIANGLES, vertices, 3);
        sceGxmSetTwoSidedEnable(render_context, SCE_GXM_TWO_SIDED_DISABLED);
        sceGxmSetFrontDepthBias(render_context, 0, 0);
        sceGxmSetBackDepthBias(render_context, 0, 0);
        error = render_end_surface();
    }
    char line[SAMPLES + 1] = { 0 };
    for (unsigned int i = 0; i < SAMPLES; i++) {
        const unsigned int at = i * 4 + 2;
        line[i] = pixels[dx == 0 ? at * SIZE + 32 : 32 * SIZE + at] == GREEN ? '#' : '.';
    }
    PRINTF(error, "%s: %s", name, line);
}
