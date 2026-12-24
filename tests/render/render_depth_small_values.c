// Checks that the depth test tells small depths apart in each depth format, like the far depths of a reversed depth
// range. The GPU tests depth as a 32 bit float, and the format is only how a surface keeps it in memory.
// Each format gets one scene on a linear A8B8G8R8 surface of 64 by 64 pixels, with a tiled depth stencil surface of
// 64 by 64 samples that is never loaded or stored, and a background depth of 0. A row of 8 pixels is for each
// depth d, from 2^-8 to 2^-36. With the depth test GREATER and depth writes on, a blue rectangle at depth d
// covers the row. Then a green rectangle at 1.5 * d covers its columns 0 to 31, and a red one at 0.5 * d its
// columns 32 to 63. All are flat.
// The test prints how many pixels of each row are green in the left half, and blue in the right half.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define ROWS 8u
#define ROW_HEIGHT (SIZE / ROWS)
#define BLACK 0xFF000000u
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u

typedef struct depth_format {
    const char *name;
    SceGxmDepthStencilFormat format;
} depth_format;

static const depth_format formats[] = {
    { "D16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16 },
    { "S8D24", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24 },
    { "DF32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32 },
};
#define FORMAT_COUNT (sizeof(formats) / sizeof(formats[0]))

static volatile unsigned int *pixels;
static void *depth_memory;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

// The depth of a row, 2^-8 and then 2^-4 of the one before
static float row_depth(unsigned int row) {
    float depth = 1.0f / 256;
    for (unsigned int i = 0; i < row; i++)
        depth /= 16;
    return depth;
}

// Draws the rows in a scene with a depth surface of format, that is waited for. Returns the first error or 0.
static int draw_scene(SceGxmDepthStencilFormat format) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                       SIZE, (void *)pixels);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&depth, format, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, SIZE, depth_memory,
                                              NULL);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth, 0.0f);
    error = render_begin_surface(target, NULL, &color, &depth, SIZE, SIZE);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_GREATER);
    sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_GREATER);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    for (unsigned int row = 0; row < ROWS; row++) {
        const float y = (float)(row * ROW_HEIGHT), z = row_depth(row);
        render_rect(program, 0, y, SIZE, y + ROW_HEIGHT, z, BLUE);
        render_rect(program, 0, y, SIZE / 2, y + ROW_HEIGHT, 1.5f * z, GREEN);
        render_rect(program, SIZE / 2, y, SIZE, y + ROW_HEIGHT, 0.5f * z, RED);
    }
    return render_end_surface();
}

static void run_format(const depth_format *format) {
    for (unsigned int i = 0; i < PIXELS; i++)
        pixels[i] = BLACK;
    const int error = draw_scene(format->format);
    PRINTF(error, "%s: scene", format->name);
    if (error < 0)
        return;
    for (unsigned int row = 0; row < ROWS; row++) {
        unsigned int nearer = 0, kept = 0;
        for (unsigned int y = row * ROW_HEIGHT; y < (row + 1) * ROW_HEIGHT; y++) {
            for (unsigned int x = 0; x < SIZE / 2; x++) {
                nearer += pixels[y * SIZE + x] == GREEN;
                kept += pixels[y * SIZE + SIZE / 2 + x] == BLUE;
            }
        }
        PRINTF(nearer, "%s, 2^-%u: pixels of the greater depth", format->name, 8 + 4 * row);
        PRINTF(kept, "%s, 2^-%u: pixels the smaller depth left", format->name, 8 + 4 * row);
    }
}

int main(void) {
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
    for (unsigned int i = 0; i < FORMAT_COUNT; i++)
        run_format(&formats[i]);
    test_exit();
    return 0;
}
