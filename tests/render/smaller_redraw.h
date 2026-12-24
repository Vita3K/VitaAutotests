// Draws to memory that several surfaces share and samples it, for the tests of what a texture samples when the last
// scene on a surface only drew to a part of it.
//
// Everything is in USER_RW_UNCACHE memory, new for each case, and nothing reads it before the texture does. The scenes
// draw one value over all of their render target, and each is waited for. A8B8G8R8 surfaces are drawn to unless noted.
// The texture is drawn 1:1 with point filtering over a linear A8B8G8R8 output that starts with other values. A U8
// texture only writes red. The test prints how many output pixels have each value.
#pragma once

#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define SURFACE_BYTES (SIZE * SIZE * 4)
// The shared memory, a color surface for the stencil scene, and the output
#define CASE_BYTES (3 * SURFACE_BYTES)
#define STEP_COUNT 4
#define VALUE_COUNT 3
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u
#define WHITE 0xFFFFFFFFu
#define BLACK 0xFF000000u

typedef enum { RGBA, U8, U5U6U5, STENCIL, STENCIL_STORED } step_format;

typedef struct step {
    step_format format;
    // In bytes from the start of the shared memory
    int offset;
    int width, height;
    // The render target
    int target_width, target_height;
    // The color or the stencil value
    unsigned int value;
} step;

typedef struct redraw_case {
    const char *name;
    SceGxmColorSurfaceType layout;
    step steps[STEP_COUNT];
    step texture;
    unsigned int values[VALUE_COUNT];
} redraw_case;

static const int target_sizes[][2] = { { 64, 64 }, { 64, 40 }, { 64, 32 }, { 64, 16 }, { 32, 32 },
                                         { 63, 64 }, { 16, 64 } };
#define TARGET_COUNT (int)(sizeof(target_sizes) / sizeof(target_sizes[0]))
static SceGxmRenderTarget *targets[TARGET_COUNT];
static SceGxmFragmentProgram *color_program, *texture_program, *red_program;

static SceGxmRenderTarget *find_target(int width, int height) {
    for (int i = 0; i < TARGET_COUNT; i++)
        if (target_sizes[i][0] == width && target_sizes[i][1] == height)
            return targets[i];
    return NULL;
}

static int init_color(SceGxmColorSurface *surface, SceGxmColorFormat format, SceGxmColorSurfaceType layout, int width,
                      int height, volatile unsigned char *memory) {
    return sceGxmColorSurfaceInit(surface, format, layout, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                  SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width, height, width, (void *)memory);
}

// Draws over all of the render target and waits for the GPU. Returns the first error or 0.
static int run_step(const step *step, SceGxmColorSurfaceType layout, volatile unsigned char *memory) {
    static const SceGxmColorFormat formats[] = { SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_FORMAT_U8_R,
                                                 SCE_GXM_COLOR_FORMAT_U5U6U5_RGB, SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                                                 SCE_GXM_COLOR_FORMAT_A8B8G8R8 };
    const int is_stencil = step->format == STENCIL || step->format == STENCIL_STORED;
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface stencil;
    int error = init_color(&color, formats[step->format], is_stencil ? SCE_GXM_COLOR_SURFACE_LINEAR : layout,
                           step->width, step->height, is_stencil ? memory + SURFACE_BYTES : memory + step->offset);
    if (error == 0 && is_stencil)
        error = sceGxmDepthStencilSurfaceInit(&stencil, SCE_GXM_DEPTH_STENCIL_FORMAT_S8,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, step->width, NULL,
                                              (void *)(memory + step->offset));
    if (error == 0 && step->format == STENCIL_STORED)
        sceGxmDepthStencilSurfaceSetForceStoreMode(&stencil, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    if (error == 0)
        error = render_begin_surface(find_target(step->target_width, step->target_height), NULL, &color,
                                     is_stencil ? &stencil : NULL, step->target_width, step->target_height);
    if (error < 0)
        return error;
    if (is_stencil) {
        sceGxmSetFrontStencilRef(render_context, step->value);
        sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                                  SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    }
    render_rect(color_program, 0, 0, step->target_width, step->target_height, 0.5f,
                is_stencil ? BLACK : BLACK | step->value);
    return render_end_surface();
}

static int init_texture(SceGxmTexture *texture, const step *sampled, SceGxmColorSurfaceType layout,
                        volatile unsigned char *memory) {
    const SceGxmTextureFormat format
        = sampled->format == U8 ? SCE_GXM_TEXTURE_FORMAT_U8_R : SCE_GXM_TEXTURE_FORMAT_A8B8G8R8;
    const void *data = (const void *)(memory + sampled->offset);
    int error;
    if (layout == SCE_GXM_COLOR_SURFACE_TILED)
        error = sceGxmTextureInitTiled(texture, data, format, sampled->width, sampled->height, 0);
    else if (layout == SCE_GXM_COLOR_SURFACE_SWIZZLED && sampled->format == RGBA)
        error = sceGxmTextureInitSwizzled(texture, data, format, sampled->width, sampled->height, 0);
    else
        error = sceGxmTextureInitLinear(texture, data, format, sampled->width, sampled->height, 0);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT);
    return error;
}

static void run_case(const redraw_case *test, volatile unsigned char *memory) {
    const step *sampled = &test->texture;
    volatile unsigned int *output_pixels = (volatile unsigned int *)(memory + 2 * SURFACE_BYTES);
    for (int i = 0; i < SIZE * SIZE; i++)
        output_pixels[i] = 0x11;

    int error = 0;
    for (int i = 0; i < STEP_COUNT && error == 0; i++)
        if (test->steps[i].width > 0)
            error = run_step(&test->steps[i], test->layout, memory);

    SceGxmTexture texture;
    SceGxmColorSurface output;
    if (error == 0)
        error = init_texture(&texture, sampled, test->layout, memory);
    if (error == 0)
        error = init_color(&output, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, sampled->width,
                           sampled->height, (volatile unsigned char *)output_pixels);
    if (error == 0)
        error = render_begin_surface(find_target(sampled->width, sampled->height), NULL, &output, NULL, sampled->width,
                                     sampled->height);
    if (error == 0) {
        render_textured_rect(sampled->format == U8 ? red_program : texture_program, &texture, 0, 0, sampled->width,
                             sampled->height, 0, 0, 1, 1);
        error = render_end_surface();
    }
    PRINTF(error, "%s: scenes", test->name);
    if (error < 0)
        return;

    for (int value = 0; value < VALUE_COUNT; value++) {
        int count = 0;
        for (int i = 0; i < sampled->width * sampled->height; i++)
            count += output_pixels[i] == test->values[value];
        PRINTF(count, "%s: pixels with 0x%08X", test->name, test->values[value]);
    }
}

static void run_cases(const redraw_case *cases, int count) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned char *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, count * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    int created = 0;
    for (int i = 0; i < TARGET_COUNT && created == 0; i++)
        created = render_create_target(target_sizes[i][0], target_sizes[i][1], &targets[i]);
    PRINT("create the render targets", created);
    // A U8 texture has one component, and the shader takes four
    static const SceGxmBlendInfo red_only
        = { SCE_GXM_COLOR_MASK_R,      SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FACTOR_ONE,
            SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO };
    color_program = render_color_program(NULL);
    texture_program = render_texture_program(NULL);
    red_program = render_texture_program_output(&red_only, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the programs", color_program == NULL || texture_program == NULL || red_program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || color_program == NULL || texture_program == NULL || red_program == NULL)
        test_exit();

    for (int i = 0; i < count; i++)
        run_case(&cases[i], memory + i * CASE_BYTES);
    test_exit();
}
