// Checks textures that read one half of each pixel of a surface, as a renderer does that keeps two values in a pixel.
// A linear F16F16F16F16 surface has 64x64 pixels in squares of 8x8, with 0 or 1 in red and 0 or 1 in blue. Red changes
// from one square to the next in a row, blue in a column. An A8B8G8R8 texture with 128 texels in a row starts at the
// first byte of the surface, where red is, and another one 4 bytes later, where blue is. A scene draws every second
// texel of one with point filtering, so that each pixel gets a half of the pixel at the same place in the surface.
// The first texture also gives blue, with coordinates that are one texel further to the right.
// The same is done with textures of a part of the surface, 32x32 pixels that start in column 16 and row 8.
// Nothing waits between the scenes. After sceGxmFinish the test counts the pixels that have the right half float in
// their first two bytes. All of it runs 3 times with other colors, and the test prints the last counts.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define SQUARE 8u
#define SURFACE_BYTES (PIXELS * 8)
#define ROUNDS 3u
#define CASES 5u

static const struct {
    const char *name;
    unsigned int column, row, size, half;
    // The texture starts at the first half all the same
    int from_first;
} cases[CASES] = {
    { "first halves", 0, 0, SIZE, 0, 0 },
    { "second halves", 0, 0, SIZE, 1, 0 },
    { "second halves, by the coordinates", 0, 0, SIZE, 1, 1 },
    { "first halves of a part", 16, 8, 32, 0, 0 },
    { "second halves of a part", 16, 8, 32, 1, 0 },
};

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *fill, *sample;
static volatile unsigned int *surface, *outputs;

// Whether the value of that half is 1 in the pixel
static int is_one(unsigned int column, unsigned int row, unsigned int half, unsigned int round) {
    return ((half ? row : column) / SQUARE + round) & 1;
}

static int begin_scene(volatile unsigned int *memory, SceGxmColorFormat format, SceGxmOutputRegisterSize size) {
    static const float half = SIZE / 2.0f;
    static const float matrix[16] = {
        2.0f / SIZE, 0, 0, 0, 0, -2.0f / SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
    };
    SceGxmColorSurface color;
    int result = sceGxmColorSurfaceInit(&color, format, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                        size, SIZE, SIZE, SIZE, (void *)memory);
    if (result == 0)
        result = sceGxmBeginScene(render_context, 0, target, NULL, NULL, NULL, &color, NULL);
    if (result < 0)
        return result;
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, half, half, half, -half, 0.0f, 1.0f);
    render_set_transform(matrix);
    return 0;
}

static int draw_surface(unsigned int round) {
    const int result = begin_scene(surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR, SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT);
    if (result < 0)
        return result;
    for (unsigned int row = 0; row < SIZE; row += SQUARE) {
        for (unsigned int column = 0; column < SIZE; column += SQUARE) {
            const unsigned int color
                = (is_one(column, row, 0, round) ? 0xFFu : 0) | (is_one(column, row, 1, round) ? 0xFF0000u : 0);
            render_rect(fill, column, row, column + SQUARE, row + SQUARE, 0, color);
        }
    }
    return sceGxmEndScene(render_context, NULL, NULL);
}

static int draw_half(unsigned int index) {
    const unsigned int size = cases[index].size;
    const unsigned int skipped = cases[index].from_first ? 0 : cases[index].half;
    const unsigned int first = (cases[index].row * SIZE + cases[index].column) * 2 + skipped;
    SceGxmTexture texture;
    const void *const texels = (const void *)(surface + first);
    int result;
    if (size == SIZE) {
        result = sceGxmTextureInitLinear(&texture, texels, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, size * 2, size, 0);
        if (result == 0)
            result = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    } else {
        // A strided texture has no filter of its own for minification
        result = sceGxmTextureInitLinearStrided(&texture, texels, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, size * 2, size,
                                                SIZE * 8);
    }
    if (result == 0)
        result = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (result == 0)
        result = begin_scene(outputs + index * PIXELS, SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                             SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT);
    if (result < 0)
        return result;
    // The center of pixel x is 0.75 texels after the start of texel 2 * x, or of the one after it
    const float left = ((cases[index].half - skipped) * 0.5f - 0.125f) / size;
    render_textured_rect(sample, &texture, 0, 0, size, size, left, 0, 1 + left, 1);
    return sceGxmEndScene(render_context, NULL, NULL);
}

// Counts the pixels with 0, or with 1 or the half float before it
static unsigned int count_right(unsigned int index, unsigned int round) {
    unsigned int count = 0;
    for (unsigned int y = 0; y < cases[index].size; y++) {
        for (unsigned int x = 0; x < cases[index].size; x++) {
            const unsigned int value = outputs[index * PIXELS + y * SIZE + x] & 0xFFFF;
            if (is_one(cases[index].column + x, cases[index].row + y, cases[index].half, round))
                count += value == 0x3C00 || value == 0x3BFF;
            else
                count += value == 0;
        }
    }
    return count;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", error);
    if (error < 0)
        test_exit();
    fill = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    if (fill != NULL)
        sample = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the programs", error);
    if (error < 0)
        test_exit();
    // The last texel of the second halves is after the surface
    surface = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SURFACE_BYTES + 4, &error);
    if (surface != NULL)
        outputs = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, CASES * PIXELS * 4, &error);
    PRINT("allocate memory", error);
    if (outputs == NULL)
        test_exit();

    unsigned int right[CASES];
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        error = draw_surface(round);
        for (unsigned int i = 0; i < CASES && error == 0; i++)
            error = draw_half(i);
        sceGxmFinish(render_context);
        for (unsigned int i = 0; i < CASES; i++)
            right[i] = count_right(i, round);
    }
    PRINT("draw the scenes", error);
    if (error < 0)
        test_exit();
    for (unsigned int i = 0; i < CASES; i++)
        PRINTF(right[i], "%s: right pixels", cases[i].name);
    test_exit();
    return 0;
}
