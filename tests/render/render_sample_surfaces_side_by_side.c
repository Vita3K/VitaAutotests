// Checks what a texture samples from surfaces that share its memory, each cleared by a scene of its own, and
// that nothing used the memory before. Every surface and texture is linear A8B8G8R8 in USER_RW_UNCACHE memory,
// with a stride of 128 pixels. The first case has a 128 by 128 texture over four 64 by 64 quarters, each cleared
// to its own color. The texture is drawn 1:1 with point filtering over a 128 by 128 output, and the test counts
// the output pixels that hold the color of each quarter. Then the top right quarter is cleared to another color,
// and the texture is drawn and counted again. The second case does the same with two 128 by 64 halves stacked,
// the top one cleared again. The third case samples a 64 by 128 texture that starts at x = 32 of the first layout,
// so it covers parts of all four quarters. Each case also counts the pixels of its surfaces in memory after its
// last scene has ended.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 128u
#define HALF 64u
#define STRIDE SIZE
#define PIXELS (SIZE * SIZE)
// The words of a case: the texture, then two outputs
#define CASE_WORDS (3 * PIXELS)
#define CASES 3
// Where the 64 wide texture of the third case starts in the first layout
#define TALL_X 32u
// A8B8G8R8 colors, with every byte 0x00 or 0xFF and alpha 0xFF
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u
#define WHITE 0xFFFFFFFFu
#define YELLOW 0xFF00FFFFu

// A rectangle of pixels that must hold color
typedef struct region {
    const char *name;
    unsigned int x, y, width, height, color;
} region;

static SceGxmRenderTarget *quarter_target, *half_target, *square_target, *tall_target;
static SceGxmFragmentProgram *texture_program;

// The quarters of the first layout, in the 128 by 128 layout
static const region quarters[] = {
    { "top left", 0, 0, HALF, HALF, RED },
    { "top right", HALF, 0, HALF, HALF, GREEN },
    { "bottom left", 0, HALF, HALF, HALF, BLUE },
    { "bottom right", HALF, HALF, HALF, HALF, WHITE },
};
// The quarters after the top right one was cleared again
static const region quarters_redrawn[] = {
    { "top left", 0, 0, HALF, HALF, RED },
    { "top right", HALF, 0, HALF, HALF, YELLOW },
    { "bottom left", 0, HALF, HALF, HALF, BLUE },
    { "bottom right", HALF, HALF, HALF, HALF, WHITE },
};
// The halves of the second case
static const region halves[] = {
    { "top", 0, 0, SIZE, HALF, RED },
    { "bottom", 0, HALF, SIZE, HALF, BLUE },
};
// The halves after the top one was cleared again
static const region halves_redrawn[] = {
    { "top", 0, 0, SIZE, HALF, GREEN },
    { "bottom", 0, HALF, SIZE, HALF, BLUE },
};
// The 64 by 128 output of the third case
static const region tall[] = {
    { "top left", 0, 0, HALF / 2, HALF, RED },
    { "top right", HALF / 2, 0, HALF / 2, HALF, GREEN },
    { "bottom left", 0, HALF, HALF / 2, HALF, BLUE },
    { "bottom right", HALF / 2, HALF, HALF / 2, HALF, WHITE },
};

// Begins a scene on the width by height surface at memory, with stride pixels per row. Returns the first error or 0.
static int begin_scene(SceGxmRenderTarget *target, volatile unsigned int *memory, unsigned int stride,
                       unsigned int width, unsigned int height) {
    SceGxmColorSurface surface;
    int result = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                        SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width,
                                        height, stride, (void *)memory);
    if (result < 0)
        return result;
    return render_begin_surface(target, NULL, &surface, NULL, width, height);
}

// Clears the width by height surface at memory, with stride pixels per row, to color in a scene that is waited for.
// Returns the first error or 0.
static int clear_surface(SceGxmRenderTarget *target, volatile unsigned int *memory, unsigned int stride,
                         unsigned int width, unsigned int height, unsigned int color) {
    int result = begin_scene(target, memory, stride, width, height);
    if (result < 0)
        return result;
    render_clear(color);
    return render_end_surface();
}

// Clears the four quarters of the first layout at memory, one scene each. Returns the first error or 0.
static int clear_quarters(volatile unsigned int *memory) {
    int error = clear_surface(quarter_target, memory, STRIDE, HALF, HALF, RED);
    if (error == 0)
        error = clear_surface(quarter_target, memory + HALF, STRIDE, HALF, HALF, GREEN);
    if (error == 0)
        error = clear_surface(quarter_target, memory + HALF * STRIDE, STRIDE, HALF, HALF, BLUE);
    if (error == 0)
        error = clear_surface(quarter_target, memory + HALF * STRIDE + HALF, STRIDE, HALF, HALF, WHITE);
    return error;
}

// Draws the width by height texture at memory, whose rows are STRIDE pixels apart, 1:1 with point filtering over
// the output at output, which is width pixels wide, in a scene that is waited for. Returns the first error or 0.
static int sample_texture(SceGxmRenderTarget *target, volatile unsigned int *memory, unsigned int width,
                          unsigned int height, volatile unsigned int *output) {
    SceGxmTexture texture;
    int result = sceGxmTextureInitLinearStrided(&texture, (const void *)memory, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8,
                                                width, height, STRIDE * 4);
    if (result == 0)
        result = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (result < 0)
        return result;
    result = begin_scene(target, output, width, width, height);
    if (result < 0)
        return result;
    render_textured_rect(texture_program, &texture, 0, 0, width, height, 0, 0, 1, 1);
    return render_end_surface();
}

// Prints how many pixels of each region, in pixels with stride pixels per row, hold the color of the region
static void report(const char *label, const volatile unsigned int *pixels, unsigned int stride, const region *regions,
                   unsigned int count) {
    for (unsigned int i = 0; i < count; i++) {
        const region *r = &regions[i];
        unsigned int matches = 0;
        for (unsigned int row = r->y; row < r->y + r->height; row++)
            for (unsigned int column = r->x; column < r->x + r->width; column++)
                matches += pixels[row * stride + column] == r->color;
        PRINTF(matches, "%s: %s", label, r->name);
    }
}

#define REPORT(label, pixels, stride, regions)                                                                         \
    report(label, pixels, stride, regions, sizeof(regions) / sizeof((regions)[0]))

// The first case: four quarters, then the top right one cleared again, with the texture over all of them
static void run_quarters(volatile unsigned int *memory) {
    volatile unsigned int *first = memory + PIXELS;
    volatile unsigned int *second = memory + 2 * PIXELS;
    int error = clear_quarters(memory);
    if (error == 0)
        error = sample_texture(square_target, memory, SIZE, SIZE, first);
    if (error == 0)
        REPORT("quarters, first sample", first, STRIDE, quarters);
    if (error == 0)
        error = clear_surface(quarter_target, memory + HALF, STRIDE, HALF, HALF, YELLOW);
    if (error == 0)
        error = sample_texture(square_target, memory, SIZE, SIZE, second);
    if (error == 0)
        REPORT("quarters, second sample", second, STRIDE, quarters_redrawn);
    if (error == 0)
        REPORT("quarters, in memory", memory, STRIDE, quarters_redrawn);
    PRINT("quarters: scenes", error);
}

// The second case: two stacked halves, then the top one cleared again, with the texture over both
static void run_halves(volatile unsigned int *memory) {
    volatile unsigned int *first = memory + PIXELS;
    volatile unsigned int *second = memory + 2 * PIXELS;
    int error = clear_surface(half_target, memory, STRIDE, SIZE, HALF, RED);
    if (error == 0)
        error = clear_surface(half_target, memory + HALF * STRIDE, STRIDE, SIZE, HALF, BLUE);
    if (error == 0)
        error = sample_texture(square_target, memory, SIZE, SIZE, first);
    if (error == 0)
        REPORT("halves, first sample", first, STRIDE, halves);
    if (error == 0)
        error = clear_surface(half_target, memory, STRIDE, SIZE, HALF, GREEN);
    if (error == 0)
        error = sample_texture(square_target, memory, SIZE, SIZE, second);
    if (error == 0)
        REPORT("halves, second sample", second, STRIDE, halves_redrawn);
    if (error == 0)
        REPORT("halves, in memory", memory, STRIDE, halves_redrawn);
    PRINT("halves: scenes", error);
}

// The third case: the first layout, with a 64 by 128 texture that starts at x = 32 of it
static void run_tall(volatile unsigned int *memory) {
    volatile unsigned int *output = memory + PIXELS;
    int error = clear_quarters(memory);
    if (error == 0)
        error = sample_texture(tall_target, memory + TALL_X, HALF, SIZE, output);
    if (error == 0)
        REPORT("tall, sample", output, HALF, tall);
    if (error == 0)
        REPORT("tall, in memory", memory, STRIDE, quarters);
    PRINT("tall: scenes", error);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(HALF, HALF, &quarter_target);
    if (error == 0)
        error = render_create_target(SIZE, HALF, &half_target);
    if (error == 0)
        error = render_create_target(SIZE, SIZE, &square_target);
    if (error == 0)
        error = render_create_target(HALF, SIZE, &tall_target);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    texture_program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the texture program", error);
    if (texture_program == NULL)
        test_exit();

    volatile unsigned int *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, CASES * CASE_WORDS * 4, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }
    run_quarters(memory);
    run_halves(memory + CASE_WORDS);
    run_tall(memory + 2 * CASE_WORDS);
    test_exit();
    return 0;
}
