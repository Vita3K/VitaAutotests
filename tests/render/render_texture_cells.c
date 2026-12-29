// Scenes that read a large texture while the CPU writes to another place of it, like a game that adds glyphs to a
// texture. In each round the CPU writes a cell of 8 by 8 texels and starts a scene that reads it. A moment later it
// writes a second cell and starts a scene that reads that one, without waiting for the first scene. The moment is
// longer in each round, and the GPU is done with both scenes before the next round.
//
// Each scene draws one pixel, with a texel of its cell. The lines have the first error and how many pixels of the
// first and of the second scenes have the color of their cell. Every cell gets a color that wasn't used before.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "render.h"
#include "test.h"

#define SIZE 1024
#define CELL_SIZE 8
// The cells are this far apart in both directions
#define CELL_DISTANCE 128
#define CELLS_PER_ROW (SIZE / CELL_DISTANCE)
#define CELLS (CELLS_PER_ROW * CELLS_PER_ROW)
#define ROUNDS 128
#define DELAY_STEP 16
#define SURFACE_SIZE 16
// What a pixel has when no scene draws it. No texel has this color.
#define NOT_DRAWN 0x12345678

static const float matrix[16] = {
    2.0f / SURFACE_SIZE, 0, 0, 0, 0, -2.0f / SURFACE_SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
};

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static SceGxmColorSurface surface;
static volatile unsigned int *pixels;
static int first_error;

static void keep_error(int error) {
    if (first_error == 0 && error < 0)
        first_error = error;
}

static unsigned int get_color(unsigned int scene) {
    return 0xFF000000 | (scene + 1) * 0x010203;
}

// The place of a texel in a swizzled texture, where the bits of its column and row take turns
static unsigned int get_swizzled_index(unsigned int column, unsigned int row) {
    unsigned int index = 0;
    for (int bit = 0; bit < 10; bit++)
        index |= (row >> bit & 1) << 2 * bit | (column >> bit & 1) << (2 * bit + 1);
    return index;
}

// Writes the cell of a scene, and draws a pixel with its middle without waiting for the scene
static void draw_cell(const SceGxmTexture *texture, volatile unsigned int *data, int swizzled, unsigned int scene) {
    // The cells of scenes that follow each other are far apart
    const unsigned int cell = scene * 37 % CELLS;
    const unsigned int column = cell % CELLS_PER_ROW * CELL_DISTANCE, row = cell / CELLS_PER_ROW * CELL_DISTANCE;
    for (unsigned int y = row; y < row + CELL_SIZE; y++) {
        for (unsigned int x = column; x < column + CELL_SIZE; x++)
            data[swizzled ? get_swizzled_index(x, y) : y * SIZE + x] = get_color(scene);
    }

    const float half = SURFACE_SIZE / 2.0f;
    const float u = (float)column / SIZE, v = (float)row / SIZE, size = (float)CELL_SIZE / SIZE;
    const int x = scene % SURFACE_SIZE, y = scene / SURFACE_SIZE;
    keep_error(sceGxmBeginScene(render_context, 0, target, NULL, NULL, NULL, &surface, NULL));
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, half, half, half, -half, 0.0f, 1.0f);
    render_set_transform(matrix);
    render_textured_rect(program, texture, x, y, x + 1, y + 1, u, v, u + size, v + size);
    keep_error(sceGxmEndScene(render_context, NULL, NULL));
}

static void test_layout(const char *name, volatile unsigned int *data, int swizzled) {
    for (unsigned int i = 0; i < SIZE * SIZE; i++)
        data[i] = 0;
    for (int i = 0; i < 2 * ROUNDS; i++)
        pixels[i] = NOT_DRAWN;
    SceGxmTexture texture;
    if (swizzled)
        keep_error(sceGxmTextureInitSwizzled(&texture, (const void *)data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SIZE,
                                             SIZE, 0));
    else
        keep_error(sceGxmTextureInitLinear(&texture, (const void *)data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SIZE,
                                           SIZE, 0));
    int right[2] = { 0, 0 };
    for (unsigned int round = 0; round < ROUNDS; round++) {
        draw_cell(&texture, data, swizzled, 2 * round);
        sceKernelDelayThread((round + 1) * DELAY_STEP);
        draw_cell(&texture, data, swizzled, 2 * round + 1);
        sceGxmFinish(render_context);
        for (int i = 0; i < 2; i++)
            right[i] += pixels[2 * round + i] == get_color(2 * round + i);
    }
    char line[100];
    test_output(line, sceClibSnprintf(line, sizeof(line), "%s: 0x%08x, %d and %d of %d\n", name, first_error, right[0],
                                      right[1], ROUNDS));
    first_error = 0;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int surface_error = 0, texture_error = 0, program_error = 0;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 2 * ROUNDS * 4, &surface_error);
    volatile unsigned int *data
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SIZE * SIZE * 4, &texture_error);
    PRINT("allocate the surface", surface_error);
    PRINT("allocate the texture", texture_error);
    PRINT("create the render target", render_create_target(SURFACE_SIZE, SURFACE_SIZE, &target));
    program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &program_error);
    PRINT("create the program", program_error);
    PRINT("initialize the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SURFACE_SIZE,
                                 SURFACE_SIZE, SURFACE_SIZE, (void *)pixels));
    if (pixels == NULL || data == NULL || target == NULL || program == NULL)
        test_exit();
    test_layout("linear", data, 0);
    test_layout("swizzled", data, 1);
    test_exit();
    return 0;
}
