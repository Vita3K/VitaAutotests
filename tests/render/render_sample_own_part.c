// Checks what a texture samples of a surface after the last scene on it already sampled the same part. The surface is a
// linear 64 by 64 A8B8G8R8 one in USER_RW_UNCACHE memory, the texture its first 32 rows. A first scene fills the
// surface with one color. Then, for each of four colors, a scene draws the left half of these rows in the color and the
// right half as the texture 1:1 with point filtering, so it only samples pixels that keep their color. The next scene
// draws the texture 1:1 to another surface. Each scene is waited for. The test counts the pixels that hold the color of
// the last scene on the left, and the first color on the right.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define ROWS 32u
#define HALF (SIZE / 2)
#define SURFACE_BYTES (SIZE * SIZE * 4)
#define FIRST_COLOR 0xFF204060u

static const unsigned int colors[] = { 0xFF0000FFu, 0xFF00FF00u, 0xFFFF0000u, 0xFF00FFFFu };

static SceGxmFragmentProgram *color_program, *texture_program;

static int init_surface(SceGxmColorSurface *surface, unsigned int *memory, unsigned int height) {
    return sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                  SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, height,
                                  SIZE, memory);
}

// Counts the pixels of color in the columns from first to first + HALF
static unsigned int count_pixels(const volatile unsigned int *output, unsigned int first, unsigned int color) {
    unsigned int count = 0;
    for (unsigned int y = 0; y < ROWS; y++)
        for (unsigned int x = first; x < first + HALF; x++)
            count += output[y * SIZE + x] == color;
    return count;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    SceGxmRenderTarget *target = NULL, *output_target = NULL;
    int error = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target of the surface", error);
    error = render_create_target(SIZE, ROWS, &output_target);
    PRINT("create the render target of the output", error);
    if (target == NULL || output_target == NULL)
        test_exit();
    color_program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("make the color program", error);
    texture_program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("make the texture program", error);
    if (color_program == NULL || texture_program == NULL)
        test_exit();

    unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 2 * SURFACE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (memory == NULL)
        test_exit();
    unsigned int *output = memory + SIZE * SIZE;

    SceGxmColorSurface surface, output_surface;
    error = init_surface(&surface, memory, SIZE);
    if (error == 0)
        error = init_surface(&output_surface, output, ROWS);
    PRINT("make the surfaces", error);
    SceGxmTexture texture;
    error = sceGxmTextureInitLinear(&texture, memory, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, SIZE, ROWS, 0);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    PRINT("make the texture", error);

    error = render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
    if (error == 0) {
        render_rect(color_program, 0, 0, SIZE, SIZE, 0.5f, FIRST_COLOR);
        error = render_end_surface();
    }
    PRINT("fill the surface", error);

    for (unsigned int i = 0; i < sizeof(colors) / sizeof(colors[0]); i++) {
        error = render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
        if (error == 0) {
            render_rect(color_program, 0, 0, HALF, ROWS, 0.5f, colors[i]);
            render_textured_rect(texture_program, &texture, HALF, 0, SIZE, ROWS, 0.5f, 0, 1, 1);
            error = render_end_surface();
        }
        PRINTF(error, "color %u: draw to the surface", i);

        error = render_begin_surface(output_target, NULL, &output_surface, NULL, SIZE, ROWS);
        if (error == 0) {
            render_textured_rect(texture_program, &texture, 0, 0, SIZE, ROWS, 0, 0, 1, 1);
            error = render_end_surface();
        }
        PRINTF(error, "color %u: sample the surface", i);
        PRINTF(count_pixels(output, 0, colors[i]), "color %u: right pixels on the left", i);
        PRINTF(count_pixels(output, HALF, FIRST_COLOR), "color %u: right pixels on the right", i);
    }
    test_exit();
    return 0;
}
