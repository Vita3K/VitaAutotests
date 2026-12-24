// Checks what textures read from surfaces that were drawn over in part, when the surface that did it was drawn to
// with another size later, or is larger than its render target. All surfaces are linear, A8B8G8R8, with a stride
// of 128 pixels, and each is cleared to one color. Textures are drawn 1:1 with point filtering into an output
// surface after the scene before has finished, and the test counts the output pixels that hold the expected
// colors. Case 1 clears a 128x64 surface, then a 128x128 one that starts 64 rows before it, then a 64x32 one at
// the start of that one, and samples the first. Case 2 clears a 128x64 surface, then a 128x128 one that starts 64
// rows before it with a 128x64 render target, so only its first 64 rows are drawn, and samples all of it. Each
// case uses memory nothing used before, in USER_RW_UNCACHE memory.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 128u
#define HALF (SIZE / 2)
#define STRIDE SIZE
#define PIXELS (SIZE * SIZE)
#define SMALL_WIDTH 64u
#define SMALL_HEIGHT 32u
// The surfaces and one output
#define CASE_WORDS (2 * PIXELS)
#define FIRST_COLOR 0xFFFF0000u
#define SECOND_COLOR 0xFF00FF00u
#define THIRD_COLOR 0xFF0000FFu

static SceGxmRenderTarget *whole_target, *half_target, *small_target;
static SceGxmFragmentProgram *sample_program;

// Clears the width by height surface at memory to color, in a scene that has finished when this returns. Returns
// the first error or 0.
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

// Draws the width by height texture at memory 1:1 with point filtering over the output surface at out, in a scene
// that has finished when this returns. Returns the first error or 0.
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

// Prints the result of a step of a case, and returns whether the case can go on
static int step(const char *name, int error) {
    PRINT(name, error);
    return error == 0;
}

// Case 1: the surface that drew over the first one gets smaller
static void drawn_smaller_later(volatile unsigned int *memory) {
    volatile unsigned int *lower = memory + HALF * STRIDE;
    volatile unsigned int *out = memory + PIXELS;

    if (!step("smaller later: clear the lower surface",
              clear_surface(half_target, lower, SIZE, HALF, FIRST_COLOR)))
        return;
    if (!step("smaller later: clear the whole surface",
              clear_surface(whole_target, memory, SIZE, SIZE, SECOND_COLOR)))
        return;
    if (!step("smaller later: clear the small surface",
              clear_surface(small_target, memory, SMALL_WIDTH, SMALL_HEIGHT, THIRD_COLOR)))
        return;
    if (!step("smaller later: sample the lower surface", sample_surface(half_target, lower, SIZE, HALF, out)))
        return;
    PRINTF(count_rect(out, 0, 0, SIZE, HALF, SECOND_COLOR), "smaller later: pixels equal to the second color");
}

// Case 2: the surface that starts before the first one is larger than its render target
static void larger_than_target(volatile unsigned int *memory) {
    volatile unsigned int *lower = memory + HALF * STRIDE;
    volatile unsigned int *out = memory + PIXELS;

    if (!step("larger than target: clear the lower surface",
              clear_surface(half_target, lower, SIZE, HALF, FIRST_COLOR)))
        return;
    if (!step("larger than target: clear the half of the whole surface",
              clear_surface(half_target, memory, SIZE, SIZE, SECOND_COLOR)))
        return;
    if (!step("larger than target: sample the whole surface",
              sample_surface(whole_target, memory, SIZE, SIZE, out)))
        return;
    PRINTF(count_rect(out, 0, 0, SIZE, HALF, SECOND_COLOR),
           "larger than target: upper pixels equal to the second color");
    PRINTF(count_rect(out, 0, HALF, SIZE, HALF, FIRST_COLOR),
           "larger than target: lower pixels equal to the first color");
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int created = render_create_target(SIZE, SIZE, &whole_target);
    if (created >= 0)
        created = render_create_target(SIZE, HALF, &half_target);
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

    drawn_smaller_later(memory);
    larger_than_target(memory + CASE_WORDS);
    test_exit();
    return 0;
}
