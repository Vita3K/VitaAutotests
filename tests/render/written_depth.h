// Samples depth that several scenes stored to the same memory, or that the CPU changed after a scene.
//
// Everything is linear, 32 pixels wide with a stride of 32, in USER_RW_UNCACHE memory. Each texture uses new memory,
// which nothing reads before the texture does. A scene draws over all of a D16 depth surface with force store on,
// over an A8B8G8R8 color surface in other memory, and is waited for. The CPU writes while no scene runs. Depth is
// stored in tiles of 32 by 32 pixels, so all surfaces have whole tiles. A stencil scene does the same with an S8
// surface in the memory of the rows, which has two rows for each one of depth. A color scene draws over a U8U8_GR
// color surface in the memory of the rows, with both bytes the high one of the depth and without a depth surface. A
// scene that doesn't store has force store off, so what it draws never gets to the memory of the rows. A scene that
// loads another surface begins with sceGxmBeginSceneEx, loads depth 0 from the output memory, stores to the rows,
// and draws nothing. A transfer scene doesn't store either. Before its draw it calls sceGxmMidSceneFlush with a
// notification, then a transfer fills the output memory with zeros, and the CPU waits for the transfer.
//
// The textures have the format U16_R, and start at row 0 with 128 rows and at row 64 with 64 rows. Each is drawn
// 1:1 with point filtering over an A8B8G8R8 output of its size. It only writes red there, over zeros. The test
// prints how many output pixels have the depth that was last written to their row, at most 1 away, for rows 0 to
// 63 and 64 to 127.
//
// The scene with the texture can also have a D16 depth surface at row 0, with force load on and force store off. It
// then has 128 rows and draws with depth writes off and without a depth test, so depth stays as it is everywhere. It
// loads the depth of the rows, or the other surface from the color memory, whose depths don't matter. It can also load
// the rows while its own surface is the other one.
#pragma once

#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 32
#define ROWS 128
#define HALF_ROWS (ROWS / 2)
#define TEXTURE_COUNT 2
// Room for a surface with 4 bytes for each pixel
#define SURFACE_BYTES (WIDTH * ROWS * 4)
// The depth, the color surface of its scenes, and the output
#define CASE_BYTES (3 * SURFACE_BYTES)
// About 0.25 and 0.75 as D16, and as red. Both bytes are the same, so it doesn't matter how the shader gets 16 bits.
#define NEAR_DEPTH 0x4040
#define FAR_DEPTH 0xC0C0
#define RED(depth) ((depth) >> 8)

typedef enum { SCENE, CPU, EMPTY_SCENE, STENCIL_SCENE, COLOR_SCENE, UNSTORED_SCENE, EMPTY_LOAD_SCENE,
               UNSTORED_TRANSFER_SCENE } writer;

typedef enum { LOAD_NOTHING, LOAD_ROWS, LOAD_OTHER, LOAD_ROWS_TO_OTHER } loader;

typedef struct write {
    // One without rows doesn't happen
    int first_row, rows;
    writer by;
    unsigned int depth;
} write;

typedef struct depth_case {
    const char *name;
    write writes[4];
    // What was last written to each half of the rows
    unsigned int expected[2];
    // What the scene with the texture loads
    loader loads;
} depth_case;

static SceGxmRenderTarget *targets[2];
static SceGxmFragmentProgram *color_program, *red_program;

static SceGxmRenderTarget *find_target(int rows) {
    return targets[rows == ROWS];
}

static int init_color(SceGxmColorSurface *surface, SceGxmColorFormat format, int rows, volatile void *memory) {
    return sceGxmColorSurfaceInit(surface, format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                  SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH, rows,
                                  WIDTH, (void *)memory);
}

static int run_write(const write *write, volatile unsigned char *memory) {
    volatile unsigned short *start = (volatile unsigned short *)memory + write->first_row * WIDTH;
    if (write->by == CPU) {
        for (int i = 0; i < write->rows * WIDTH; i++)
            start[i] = write->depth;
        return 0;
    }
    SceGxmColorSurface color;
    if (write->by == COLOR_SCENE) {
        int error = init_color(&color, SCE_GXM_COLOR_FORMAT_U8U8_GR, write->rows, start);
        if (error == 0)
            error = render_begin_surface(find_target(write->rows), NULL, &color, NULL, WIDTH, write->rows);
        if (error < 0)
            return error;
        render_rect(color_program, 0, 0, WIDTH, write->rows, 0.5f, RED(write->depth) * 0x01010101u);
        return render_end_surface();
    }
    const int stencil = write->by == STENCIL_SCENE;
    const int rows = stencil ? write->rows * 2 : write->rows;
    SceGxmDepthStencilSurface depth;
    int error = init_color(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, rows, memory + SURFACE_BYTES);
    if (error == 0)
        error = stencil
            ? sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_S8,
                                            SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, WIDTH, NULL, (void *)start)
            : sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_D16,
                                            SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, WIDTH, (void *)start, NULL);
    if (error < 0)
        return error;
    if (write->by != UNSTORED_SCENE && write->by != UNSTORED_TRANSFER_SCENE)
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    if (write->by == EMPTY_LOAD_SCENE) {
        SceGxmDepthStencilSurface other;
        error = sceGxmDepthStencilSurfaceInit(&other, SCE_GXM_DEPTH_STENCIL_FORMAT_D16,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, WIDTH,
                                              (void *)(memory + 2 * SURFACE_BYTES), NULL);
        if (error < 0)
            return error;
        sceGxmDepthStencilSurfaceSetForceLoadMode(&other, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
        error = sceGxmBeginSceneEx(render_context, 0, find_target(rows), NULL, NULL, NULL, &color, &other, &depth);
        return error < 0 ? error : render_end_surface();
    }
    error = render_begin_surface(find_target(rows), NULL, &color, &depth, WIDTH, rows);
    if (error < 0)
        return error;
    if (write->by == UNSTORED_TRANSFER_SCENE) {
        SceGxmNotification flushed = { sceGxmGetNotificationRegion(), 1 };
        error = sceGxmMidSceneFlush(render_context, 0, NULL, &flushed);
        if (error == 0)
            error = sceGxmTransferFill(0, SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR, (void *)(memory + 2 * SURFACE_BYTES),
                                       0, 0, WIDTH, ROWS, WIDTH * 4, NULL, 0, NULL);
        if (error == 0)
            error = sceGxmTransferFinish();
        if (error < 0) {
            render_end_surface();
            return error;
        }
    }
    if (write->by != EMPTY_SCENE) {
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetFrontStencilRef(render_context, write->depth & 0xFF);
        sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                                  SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
        render_rect(color_program, 0, 0, WIDTH, rows, write->depth / 65536.0f, 0xFFFFFFFF);
    }
    return render_end_surface();
}

static int begin_texture_scene(const depth_case *test, int rows, volatile unsigned char *memory,
                               const SceGxmColorSurface *output) {
    if (test->loads == LOAD_NOTHING)
        return render_begin_surface(find_target(rows), NULL, output, NULL, WIDTH, rows);
    SceGxmDepthStencilSurface depth, other;
    int error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_D16,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, WIDTH, (void *)memory, NULL);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&other, SCE_GXM_DEPTH_STENCIL_FORMAT_D16,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, WIDTH,
                                              (void *)(memory + SURFACE_BYTES), NULL);
    if (error < 0)
        return error;
    SceGxmDepthStencilSurface *loaded = test->loads == LOAD_OTHER ? &other : &depth;
    sceGxmDepthStencilSurfaceSetForceLoadMode(loaded, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    const SceGxmDepthStencilSurface *drawn = test->loads == LOAD_ROWS_TO_OTHER ? &other : &depth;
    error = render_begin_surface_load(find_target(rows), NULL, output, loaded, drawn, WIDTH, rows);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    return 0;
}

static void run_case(const depth_case *test, int first_row, volatile unsigned char *memory) {
    const int rows = ROWS - first_row;
    const int scene_rows = test->loads == LOAD_NOTHING ? rows : ROWS;
    volatile unsigned int *output_pixels = (volatile unsigned int *)(memory + 2 * SURFACE_BYTES);
    for (int i = 0; i < WIDTH * rows; i++)
        output_pixels[i] = 0;

    int error = 0;
    for (int i = 0; i < 4 && error == 0; i++)
        if (test->writes[i].rows > 0)
            error = run_write(&test->writes[i], memory);

    SceGxmTexture texture;
    SceGxmColorSurface output;
    if (error == 0)
        error = sceGxmTextureInitLinear(&texture, (const void *)(memory + first_row * WIDTH * 2),
                                        SCE_GXM_TEXTURE_FORMAT_U16_R, WIDTH, rows, 0);
    if (error == 0)
        error = init_color(&output, SCE_GXM_COLOR_FORMAT_A8B8G8R8, scene_rows, output_pixels);
    if (error == 0)
        error = begin_texture_scene(test, scene_rows, memory, &output);
    if (error == 0) {
        sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
        sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
        render_textured_rect(red_program, &texture, 0, 0, WIDTH, rows, 0, 0, 1, 1);
        error = render_end_surface();
    }
    PRINTF(error, "%s, texture from row %d: scenes", test->name, first_row);
    if (error < 0)
        return;

    for (int half = first_row / HALF_ROWS; half < 2; half++) {
        const unsigned int red = RED(test->expected[half]);
        int count = 0;
        for (int i = 0; i < WIDTH * HALF_ROWS; i++) {
            const unsigned int pixel = output_pixels[(half * HALF_ROWS - first_row) * WIDTH + i];
            count += pixel >= red - 1 && pixel <= red + 1;
        }
        PRINTF(count, "%s, texture from row %d: last depths in rows from %d", test->name, first_row, half * HALF_ROWS);
    }
}

static void run_cases(const depth_case *cases, int count) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned char *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                           count * TEXTURE_COUNT * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    int created = render_create_target(WIDTH, HALF_ROWS, &targets[0]);
    if (created == 0)
        created = render_create_target(WIDTH, ROWS, &targets[1]);
    PRINT("create the render targets", created);
    // A U16 texture has one component, and the shader takes four
    static const SceGxmBlendInfo red_only
        = { SCE_GXM_COLOR_MASK_R,      SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FACTOR_ONE,
            SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO };
    color_program = render_color_program(NULL);
    red_program = render_texture_program_output(&red_only, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the programs", color_program == NULL || red_program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || color_program == NULL || red_program == NULL)
        test_exit();

    for (int i = 0; i < count; i++)
        for (int half = 0; half < TEXTURE_COUNT; half++)
            run_case(&cases[i], half * HALF_ROWS, memory + (i * TEXTURE_COUNT + half) * CASE_BYTES);
    test_exit();
}
