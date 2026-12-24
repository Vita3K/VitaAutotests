// Checks what textures sample when the memory of two surfaces overlaps, and nothing read the memory before. Both
// surfaces are A8B8G8R8 linear, 64 pixels wide with a stride of 64. The first is 64 rows tall, and the second starts
// 32 rows after it in memory, so rows 32 to 63 of the first are rows 0 to 31 of the second. A scene clears the first
// to red and the second to green. Then a 64 by 96 texture over the memory of both is sampled, and each surface is
// sampled as a 64 by 64 texture. Each sample is drawn 1:1 with point filtering over an output of the texture's size,
// in a scene that is waited for, and the test counts the output pixels that hold the color expected in each set of
// rows. Then a scene clears the first surface to blue, and the three textures are sampled and counted again.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 64u
#define SURFACE_ROWS 64u
// The second surface starts this many rows after the first in memory
#define SECOND_ROW 32u
#define MEMORY_ROWS (SECOND_ROW + SURFACE_ROWS)
// A8B8G8R8 colors, with every byte 0x00 or 0xFF and alpha 0xFF
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u

static SceGxmRenderTarget *square_target, *tall_target;
static SceGxmFragmentProgram *texture_program;

// Returns memory for rows rows of surfaces. Ends the test when it can't be made.
static volatile unsigned int *surface_memory(unsigned int rows) {
    int error = 0;
    volatile unsigned int *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, rows * WIDTH * 4, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }
    return memory;
}

// Makes the color surface of rows rows at memory, with the stride of the surfaces. Returns the first error or 0.
static int init_surface(SceGxmColorSurface *surface, volatile unsigned int *memory, unsigned int rows) {
    return sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                  SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH, rows,
                                  WIDTH, (void *)memory);
}

// Clears the surface of SURFACE_ROWS rows at memory to color, in a scene that is waited for. Returns the first
// error or 0.
static int clear_surface(volatile unsigned int *memory, unsigned int color) {
    SceGxmColorSurface surface;
    int result = init_surface(&surface, memory, SURFACE_ROWS);
    if (result < 0)
        return result;
    result = render_begin_surface(square_target, NULL, &surface, NULL, WIDTH, SURFACE_ROWS);
    if (result < 0)
        return result;
    render_clear(color);
    return render_end_surface();
}

// Draws the texture of rows rows at memory 1:1 over the output at output, in a scene that is waited for. Returns
// the first error or 0.
static int sample_into(SceGxmRenderTarget *target, volatile unsigned int *memory, unsigned int rows,
                       volatile unsigned int *output) {
    SceGxmTexture texture;
    int result = sceGxmTextureInitLinear(&texture, (const void *)memory, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, WIDTH,
                                         rows, 0);
    if (result == 0)
        result = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (result == 0)
        result = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (result < 0)
        return result;
    // Zero pixels match none of the expected colors, since those have alpha 0xFF
    for (unsigned int i = 0; i < rows * WIDTH; i++)
        output[i] = 0;
    SceGxmColorSurface surface;
    result = init_surface(&surface, output, rows);
    if (result < 0)
        return result;
    result = render_begin_surface(target, NULL, &surface, NULL, WIDTH, rows);
    if (result < 0)
        return result;
    render_textured_rect(texture_program, &texture, 0, 0, WIDTH, rows, 0, 0, 1, 1);
    return render_end_surface();
}

// Runs sample_into() and prints its error as name. Ends the test when it fails.
static void sample_checked(const char *name, SceGxmRenderTarget *target, volatile unsigned int *memory,
                           unsigned int rows, volatile unsigned int *output) {
    const int error = sample_into(target, memory, rows, output);
    PRINT(name, error);
    if (error < 0)
        test_exit();
}

// Counts the pixels of rows first to first + rows - 1 of output that hold color
static unsigned int count_pixels(const volatile unsigned int *output, unsigned int first, unsigned int rows,
                                 unsigned int color) {
    unsigned int pixels = 0;
    for (unsigned int i = first * WIDTH; i < (first + rows) * WIDTH; i++)
        pixels += output[i] == color;
    return pixels;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(WIDTH, SURFACE_ROWS, &square_target);
    if (error == 0)
        error = render_create_target(WIDTH, MEMORY_ROWS, &tall_target);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    texture_program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the texture program", error);
    if (error < 0)
        test_exit();

    volatile unsigned int *memory = surface_memory(MEMORY_ROWS);
    volatile unsigned int *second = memory + SECOND_ROW * WIDTH;
    volatile unsigned int *output = surface_memory(MEMORY_ROWS);

    error = clear_surface(memory, RED);
    if (error == 0)
        error = clear_surface(second, GREEN);
    PRINT("scenes that clear the surfaces", error);
    if (error < 0)
        test_exit();
    sample_checked("scene of the 96 rows", tall_target, memory, MEMORY_ROWS, output);
    PRINT("96 rows, red in rows 0 to 31", count_pixels(output, 0, SECOND_ROW, RED));
    PRINT("96 rows, green in rows 32 to 95", count_pixels(output, SECOND_ROW, 64, GREEN));
    sample_checked("scene of the first surface", square_target, memory, SURFACE_ROWS, output);
    PRINT("first surface, red in rows 0 to 31", count_pixels(output, 0, 32, RED));
    PRINT("first surface, green in rows 32 to 63", count_pixels(output, 32, 32, GREEN));
    sample_checked("scene of the second surface", square_target, second, SURFACE_ROWS, output);
    PRINT("second surface, green in rows 0 to 63", count_pixels(output, 0, 64, GREEN));

    error = clear_surface(memory, BLUE);
    PRINT("scene that clears the first surface again", error);
    if (error < 0)
        test_exit();
    sample_checked("scene of the 96 rows again", tall_target, memory, MEMORY_ROWS, output);
    PRINT("96 rows, blue in rows 0 to 63", count_pixels(output, 0, 64, BLUE));
    PRINT("96 rows, green in rows 64 to 95", count_pixels(output, 64, 32, GREEN));
    sample_checked("scene of the first surface again", square_target, memory, SURFACE_ROWS, output);
    PRINT("first surface, blue in rows 0 to 63", count_pixels(output, 0, 64, BLUE));
    sample_checked("scene of the second surface again", square_target, second, SURFACE_ROWS, output);
    PRINT("second surface, blue in rows 0 to 31", count_pixels(output, 0, 32, BLUE));
    PRINT("second surface, green in rows 32 to 63", count_pixels(output, 32, 32, GREEN));
    test_exit();
    return 0;
}
