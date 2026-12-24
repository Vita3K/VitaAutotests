// Samples memory that several scenes drew to, when the last scene on a surface only drew to its first rows and other
// surfaces share the memory of the rest.
//
// Everything is linear, 64 pixels wide with a stride of 64, in USER_RW_UNCACHE memory. Each texture uses new memory,
// which nothing reads before the texture does. The scenes draw over all of their surface, and each is waited for. The
// scenes of the stencil surfaces draw to a color surface in other memory. Stencil is stored in tiles of 32 by 32 pixels,
// so all surfaces have whole tiles.
//
// The textures have the format of the color surfaces and start at row 0 with 128 rows, at row 32 with 32 rows and at
// row 64 with 64 rows. Each is drawn 1:1 with point filtering over an A8B8G8R8 output of its size. A U8 texture only
// writes red there, over pixels with another red and zeros in the other components. The test prints how many output
// pixels have the value of the scene that last drew to their row, for rows 0 to 31, 32 to 63 and 64 to 127.
#pragma once

#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 64
#define ROWS 128
// Room for a surface with 4 bytes for each pixel
#define SURFACE_BYTES (WIDTH * ROWS * 4)
// The shared memory, a color surface for the stencil scenes, and the output
#define CASE_BYTES (3 * SURFACE_BYTES)
#define SIZE_COUNT 3
#define BLACK 0xFF000000u

static const int target_rows[SIZE_COUNT] = { 32, 64, 128 };
static SceGxmRenderTarget *targets[SIZE_COUNT];
static SceGxmFragmentProgram *color_program, *texture_program, *red_program;

typedef enum surface_kind { COLOR, STENCIL, STENCIL_NOT_STORED } surface_kind;

typedef struct scene {
    int first_row, rows;
    surface_kind kind;
    // The color or the stencil value
    unsigned int value;
} scene;

typedef struct redraw_case {
    const char *name;
    int is_u8;
    // One without rows is not drawn
    scene scenes[4];
    // What the last scene drew to rows 0 to 31, 32 to 63 and 64 to 127
    unsigned int expected[3];
} redraw_case;

static const struct {
    const char *name;
    int first_row, rows;
} textures[] = {
    { "rows 0 to 127", 0, 128 },
    { "rows 32 to 63", 32, 32 },
    { "rows 64 to 127", 64, 64 },
};
#define TEXTURE_COUNT (int)(sizeof(textures) / sizeof(textures[0]))

static const struct {
    const char *name;
    int first, end;
} bands[3] = { { "rows 0 to 31", 0, 32 }, { "rows 32 to 63", 32, 64 }, { "rows 64 to 127", 64, 128 } };

static SceGxmRenderTarget *find_target(int rows) {
    return targets[rows == 32 ? 0 : rows == 64 ? 1 : 2];
}

static int init_color(SceGxmColorSurface *surface, int is_u8, int rows, volatile unsigned char *memory) {
    return sceGxmColorSurfaceInit(surface, is_u8 ? SCE_GXM_COLOR_FORMAT_U8_R : SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                                  SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                  SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH, rows, WIDTH, (void *)memory);
}

// Draws over all of a surface in the shared memory and waits for the GPU. Returns the first error or 0.
static int run_scene(const scene *scene, int is_u8, volatile unsigned char *memory) {
    volatile unsigned char *start = memory + scene->first_row * WIDTH * (is_u8 ? 1 : 4);
    const int is_stencil = scene->kind != COLOR;
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface stencil;
    int error = init_color(&color, is_u8 && !is_stencil, scene->rows, is_stencil ? memory + SURFACE_BYTES : start);
    if (error == 0 && is_stencil) {
        error = sceGxmDepthStencilSurfaceInit(&stencil, SCE_GXM_DEPTH_STENCIL_FORMAT_S8,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, WIDTH, NULL, (void *)start);
        if (scene->kind == STENCIL)
            sceGxmDepthStencilSurfaceSetForceStoreMode(&stencil, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    }
    if (error == 0)
        error = render_begin_surface(find_target(scene->rows), NULL, &color, is_stencil ? &stencil : NULL, WIDTH,
                                     scene->rows);
    if (error < 0)
        return error;
    if (is_stencil) {
        sceGxmSetFrontStencilRef(render_context, scene->value);
        sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                                  SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    }
    render_rect(color_program, 0, 0, WIDTH, scene->rows, 0.5f, is_stencil ? BLACK : BLACK | scene->value);
    return render_end_surface();
}

static void run_case(const redraw_case *test, int sampled, volatile unsigned char *memory) {
    const int first_row = textures[sampled].first_row, rows = textures[sampled].rows, is_u8 = test->is_u8;
    volatile unsigned int *output_pixels = (volatile unsigned int *)(memory + 2 * SURFACE_BYTES);
    for (int i = 0; i < WIDTH * rows; i++)
        output_pixels[i] = 0x11;

    int error = 0;
    for (int i = 0; i < 4 && error == 0; i++)
        if (test->scenes[i].rows > 0)
            error = run_scene(&test->scenes[i], is_u8, memory);

    SceGxmTexture texture;
    SceGxmColorSurface output;
    if (error == 0)
        error = sceGxmTextureInitLinear(&texture, (const void *)(memory + first_row * WIDTH * (is_u8 ? 1 : 4)),
                                        is_u8 ? SCE_GXM_TEXTURE_FORMAT_U8_R : SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, WIDTH,
                                        rows, 0);
    if (error == 0)
        error = init_color(&output, 0, rows, (volatile unsigned char *)output_pixels);
    if (error == 0)
        error = render_begin_surface(find_target(rows), NULL, &output, NULL, WIDTH, rows);
    if (error == 0) {
        sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
        sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
        render_textured_rect(is_u8 ? red_program : texture_program, &texture, 0, 0, WIDTH, rows, 0, 0, 1, 1);
        error = render_end_surface();
    }
    PRINTF(error, "%s, texture of %s: scenes", test->name, textures[sampled].name);
    if (error < 0)
        return;

    for (int band = 0; band < 3; band++) {
        if (bands[band].first < first_row || bands[band].end > first_row + rows)
            continue;
        int count = 0;
        for (int i = (bands[band].first - first_row) * WIDTH; i < (bands[band].end - first_row) * WIDTH; i++)
            count += output_pixels[i] == test->expected[band];
        PRINTF(count, "%s, texture of %s: pixels of the last scene in %s", test->name, textures[sampled].name,
               bands[band].name);
    }
}

static void run_cases(const redraw_case *cases, int count) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned char *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                           count * TEXTURE_COUNT * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    int created = 0;
    for (int i = 0; i < SIZE_COUNT && created == 0; i++)
        created = render_create_target(WIDTH, target_rows[i], &targets[i]);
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
        for (int sampled = 0; sampled < TEXTURE_COUNT; sampled++)
            run_case(&cases[i], sampled, memory + (i * TEXTURE_COUNT + sampled) * CASE_BYTES);
    test_exit();
}
