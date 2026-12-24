// Checks what a texture samples from memory that a scene stored depth to and transfers wrote to after it.
//
// Each case uses new USER_RW_UNCACHE memory, which nothing reads before the texture does. A scene draws at depth 0.5
// over all of a linear DF32 depth surface of 64 by 64 pixels, with force store on and a color surface in other memory.
// Then transfers write green to parts of that memory, as 4 byte pixels with the rows of the depth surface. Each is
// waited for before the next one starts. The memory is drawn as an A8B8G8R8 texture of 64 by 64 pixels 1:1 with point
// filtering, over a linear A8B8G8R8 output that starts with other values. The cases:
// - "half of the rows", "half of the columns": one fill of the first 32 rows or columns
// - "both halves of the columns": two fills side by side
// - "smaller scene between": a fill of the last 32 rows, then a scene like the first one with half of the rows, then
//   a fill of the first 32 rows
// - "smaller scene last": a fill of all rows, then a scene like the first one with half of the rows
// - "copy from the last row": a copy to all of the memory, whose rows go backwards
// The test prints how many output pixels are green, and how many have the bits of the depth 0.5. Each count only has the
// pixels where the last write should have left that value.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define HALF (SIZE / 2)
#define PIXELS (SIZE * SIZE)
#define ROW_BYTES (SIZE * 4)
// The shared memory, the color surface of the depth scenes, the source of the copy and the output
#define CASE_SURFACES 4
#define GREEN 0xFF00FF00u
#define BLACK 0xFF000000u
// 0.5 as a float
#define DEPTH 0x3F000000u

typedef enum { HALF_ROWS, HALF_COLUMNS, BOTH_COLUMNS, SCENE_BETWEEN, SCENE_LAST, BACKWARDS, CASE_COUNT } test_case;
static const char *const names[CASE_COUNT]
    = { "half of the rows",      "half of the columns", "both halves of the columns",
        "smaller scene between", "smaller scene last",  "copy from the last row" };

static SceGxmRenderTarget *target, *half_target;
static SceGxmFragmentProgram *color_program, *texture_program;

static int init_color(SceGxmColorSurface *surface, volatile unsigned int *pixels, int rows) {
    return sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                  SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, rows,
                                  SIZE, (void *)pixels);
}

// Stores the depth 0.5 to the first rows of the shared memory
static int depth_scene(volatile unsigned int *shared, volatile unsigned int *color, int rows) {
    SceGxmColorSurface surface;
    SceGxmDepthStencilSurface depth;
    int error = init_color(&surface, color, rows);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, (void *)shared, NULL);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = render_begin_surface(rows == SIZE ? target : half_target, NULL, &surface, &depth, SIZE, rows);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    render_rect(color_program, 0, 0, SIZE, rows, 0.5f, BLACK);
    return render_end_surface();
}

static int fill(volatile unsigned int *shared, int x, int y, int columns, int rows) {
    const int error = sceGxmTransferFill(GREEN, SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR, (void *)shared, x, y, columns,
                                         rows, ROW_BYTES, NULL, 0, NULL);
    return error == 0 ? sceGxmTransferFinish() : error;
}

static int copy_backwards(volatile unsigned int *shared, volatile unsigned int *source) {
    const int error
        = sceGxmTransferCopy(SIZE, SIZE, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE, SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR,
                             SCE_GXM_TRANSFER_LINEAR, (const void *)source, 0, 0, ROW_BYTES,
                             SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR, SCE_GXM_TRANSFER_LINEAR,
                             (void *)(shared + (SIZE - 1) * SIZE), 0, 0, -ROW_BYTES, NULL, 0, NULL);
    return error == 0 ? sceGxmTransferFinish() : error;
}

static int write_parts(test_case index, volatile unsigned int *shared) {
    volatile unsigned int *color = shared + PIXELS, *source = color + PIXELS;
    int error;
    switch (index) {
    case HALF_ROWS:
        return fill(shared, 0, 0, SIZE, HALF);
    case HALF_COLUMNS:
        return fill(shared, 0, 0, HALF, SIZE);
    case BOTH_COLUMNS:
        error = fill(shared, 0, 0, HALF, SIZE);
        return error == 0 ? fill(shared, HALF, 0, HALF, SIZE) : error;
    case SCENE_BETWEEN:
        error = fill(shared, 0, HALF, SIZE, HALF);
        if (error == 0)
            error = depth_scene(shared, color, HALF);
        return error == 0 ? fill(shared, 0, 0, SIZE, HALF) : error;
    case SCENE_LAST:
        error = fill(shared, 0, 0, SIZE, SIZE);
        return error == 0 ? depth_scene(shared, color, HALF) : error;
    default:
        return copy_backwards(shared, source);
    }
}

static int sample_scene(volatile unsigned int *shared, volatile unsigned int *output_pixels) {
    SceGxmTexture texture;
    SceGxmColorSurface output;
    int error = sceGxmTextureInitLinear(&texture, (const void *)shared, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, SIZE, SIZE, 0);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = init_color(&output, output_pixels, SIZE);
    if (error == 0)
        error = render_begin_surface(target, NULL, &output, NULL, SIZE, SIZE);
    if (error < 0)
        return error;
    render_textured_rect(texture_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
    return render_end_surface();
}

// Whether a scene was the last to write to the pixel
static int has_depth(test_case index, int x, int y) {
    switch (index) {
    case HALF_ROWS:
        return y >= HALF;
    case HALF_COLUMNS:
        return x >= HALF;
    case SCENE_LAST:
        return y < HALF;
    default:
        return 0;
    }
}

static void run_case(test_case index, volatile unsigned int *shared) {
    const char *name = names[index];
    volatile unsigned int *color = shared + PIXELS, *source = color + PIXELS, *output = source + PIXELS;
    for (int i = 0; i < PIXELS; i++) {
        source[i] = GREEN;
        output[i] = 0x11;
    }

    int error = depth_scene(shared, color, SIZE);
    if (error == 0)
        error = write_parts(index, shared);
    if (error == 0)
        error = sample_scene(shared, output);
    PRINTF(error, "%s: scenes", name);
    if (error < 0)
        return;

    int green = 0, depth = 0;
    for (int i = 0; i < PIXELS; i++) {
        if (has_depth(index, i % SIZE, i / SIZE))
            depth += output[i] == DEPTH;
        else
            green += output[i] == GREEN;
    }
    PRINTF(green, "%s: green pixels", name);
    PRINTF(depth, "%s: depth pixels", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          CASE_COUNT * CASE_SURFACES * PIXELS * 4, &error);
    PRINT("allocate the memory", error);
    int created = render_create_target(SIZE, SIZE, &target);
    if (created == 0)
        created = render_create_target(SIZE, HALF, &half_target);
    PRINT("create the render targets", created);
    color_program = render_color_program(NULL);
    texture_program = render_texture_program(NULL);
    PRINT("create the programs", color_program == NULL || texture_program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || color_program == NULL || texture_program == NULL)
        test_exit();

    for (int i = 0; i < CASE_COUNT; i++)
        run_case(i, memory + i * CASE_SURFACES * PIXELS);
    test_exit();
    return 0;
}
