// Checks that a surface reads back what was drawn to a smaller surface inside its memory, and what a later
// scene drew over it. A 128x128 surface is cleared to one color. A 64x32 surface with the same stride, at
// pixel (32, 64) of it, is then cleared to a second color. Textures of both are drawn 1:1 with point filtering
// into output surfaces of the same size, after each scene has finished, and the test counts the output pixels
// that hold the expected colors. Case 1 clears the big surface, then the small one, and samples both. Then it
// clears the big surface to a third color and samples the small one. Case 2 clears the small surface, then the
// big one to the third color, and samples the small one. Each case uses memory nothing used before, and every
// surface is linear, A8B8G8R8, in USER_RW_UNCACHE memory.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define BIG_SIZE 128u
#define BIG_PIXELS (BIG_SIZE * BIG_SIZE)
#define STRIDE BIG_SIZE
#define SMALL_WIDTH 64u
#define SMALL_HEIGHT 32u
// The outputs of the small surface have its stride
#define SMALL_OUT_WORDS (STRIDE * SMALL_HEIGHT)
#define SMALL_X 32u
#define SMALL_Y 64u
#define SMALL_OFFSET (SMALL_Y * STRIDE + SMALL_X)
// The big surface, an output of the big one, and two outputs of the small one
#define CASE_WORDS (2 * BIG_PIXELS + 2 * SMALL_OUT_WORDS)
#define FIRST_COLOR 0xFFFF0000u
#define SECOND_COLOR 0xFF00FF00u
#define THIRD_COLOR 0xFF0000FFu

static SceGxmRenderTarget *big_target, *small_target;
static SceGxmFragmentProgram *sample_program;

// Clears the width by height surface at memory to color, in a scene that has finished when this returns.
// Returns the first error or 0.
static int clear_surface(SceGxmRenderTarget *target, volatile unsigned int *memory, unsigned int width,
                         unsigned int height, unsigned int color) {
    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width,
                                       height, STRIDE, (void *)memory);
    if (error == 0)
        error = render_begin_surface(target, NULL, &surface, NULL, width, height);
    if (error == 0) {
        render_clear(color);
        error = render_end_surface();
    }
    return error;
}

// Draws the width by height texture at memory 1:1 with point filtering over the output surface at out, in a
// scene that has finished when this returns. Returns the first error or 0.
static int sample_surface(SceGxmRenderTarget *target, volatile unsigned int *memory, unsigned int width,
                          unsigned int height, volatile unsigned int *out) {
    SceGxmTexture texture;
    SceGxmColorSurface surface;
    int error = sceGxmTextureInitLinearStrided(&texture, (const void *)memory, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8,
                                               width, height, STRIDE * sizeof(unsigned int));
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width,
                                       height, STRIDE, (void *)out);
    if (error == 0)
        error = render_begin_surface(target, NULL, &surface, NULL, width, height);
    if (error == 0) {
        render_textured_rect(sample_program, &texture, 0, 0, width, height, 0, 0, 1, 1);
        error = render_end_surface();
    }
    return error;
}

// Counts the pixels of the w by h rectangle at (x, y) of a surface with stride STRIDE that hold color
static unsigned int count_rect(const volatile unsigned int *pixels, unsigned int x, unsigned int y, unsigned int w,
                               unsigned int h, unsigned int color) {
    unsigned int count = 0;
    for (unsigned int row = y; row < y + h; row++)
        for (unsigned int col = x; col < x + w; col++)
            count += pixels[row * STRIDE + col] == color;
    return count;
}

// Counts the pixels of the big output outside the small rectangle that hold color
static unsigned int count_around(const volatile unsigned int *big_out, unsigned int color) {
    return count_rect(big_out, 0, 0, BIG_SIZE, BIG_SIZE, color)
           - count_rect(big_out, SMALL_X, SMALL_Y, SMALL_WIDTH, SMALL_HEIGHT, color);
}

// Prints the result of a step of a case, and returns whether the case can go on
static int step(const char *name, int error) {
    PRINT(name, error);
    return error == 0;
}

// Case 1: the big surface is cleared first, then the small one inside it
static void big_then_small(volatile unsigned int *memory) {
    volatile unsigned int *small = memory + SMALL_OFFSET;
    volatile unsigned int *big_out = memory + BIG_PIXELS;
    volatile unsigned int *small_out = memory + 2 * BIG_PIXELS;
    volatile unsigned int *small_out_later = small_out + SMALL_OUT_WORDS;

    if (!step("big then small: clear the big surface",
              clear_surface(big_target, memory, BIG_SIZE, BIG_SIZE, FIRST_COLOR)))
        return;
    if (!step("big then small: clear the small surface",
              clear_surface(small_target, small, SMALL_WIDTH, SMALL_HEIGHT, SECOND_COLOR)))
        return;
    if (!step("big then small: sample the big surface",
              sample_surface(big_target, memory, BIG_SIZE, BIG_SIZE, big_out)))
        return;
    PRINTF(count_rect(big_out, SMALL_X, SMALL_Y, SMALL_WIDTH, SMALL_HEIGHT, SECOND_COLOR),
           "big then small: big inside, pixels equal to the second color");
    PRINTF(count_around(big_out, FIRST_COLOR), "big then small: big around, pixels equal to the first color");
    if (!step("big then small: sample the small surface",
              sample_surface(small_target, small, SMALL_WIDTH, SMALL_HEIGHT, small_out)))
        return;
    PRINTF(count_rect(small_out, 0, 0, SMALL_WIDTH, SMALL_HEIGHT, SECOND_COLOR),
           "big then small: small, pixels equal to the second color");
    if (!step("big then small: clear the big surface to the third color",
              clear_surface(big_target, memory, BIG_SIZE, BIG_SIZE, THIRD_COLOR)))
        return;
    if (!step("big then small: sample the small surface again",
              sample_surface(small_target, small, SMALL_WIDTH, SMALL_HEIGHT, small_out_later)))
        return;
    PRINTF(count_rect(small_out_later, 0, 0, SMALL_WIDTH, SMALL_HEIGHT, THIRD_COLOR),
           "big then small: small after the third color, pixels equal to the third color");
}

// Case 2: the small surface is cleared first, then the big one over it
static void small_then_big(volatile unsigned int *memory) {
    volatile unsigned int *small = memory + SMALL_OFFSET;
    volatile unsigned int *small_out = memory + 2 * BIG_PIXELS;

    if (!step("small then big: clear the small surface",
              clear_surface(small_target, small, SMALL_WIDTH, SMALL_HEIGHT, SECOND_COLOR)))
        return;
    if (!step("small then big: clear the big surface",
              clear_surface(big_target, memory, BIG_SIZE, BIG_SIZE, THIRD_COLOR)))
        return;
    if (!step("small then big: sample the small surface",
              sample_surface(small_target, small, SMALL_WIDTH, SMALL_HEIGHT, small_out)))
        return;
    PRINTF(count_rect(small_out, 0, 0, SMALL_WIDTH, SMALL_HEIGHT, THIRD_COLOR),
           "small then big: small, pixels equal to the third color");
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int created = render_create_target(BIG_SIZE, BIG_SIZE, &big_target);
    if (created >= 0)
        created = render_create_target(SMALL_WIDTH, SMALL_HEIGHT, &small_target);
    PRINT("create the render targets", created);
    if (created < 0)
        test_exit();
    int error = 0;
    sample_program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the sample program", error);
    if (error < 0)
        test_exit();
    const unsigned int bytes = 2 * CASE_WORDS * sizeof(unsigned int);
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, bytes, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }

    big_then_small(memory);
    small_then_big(memory + CASE_WORDS);
    test_exit();
    return 0;
}
