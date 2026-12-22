// Checks that a surface's pixels stay in memory when the next scene draws to a smaller surface inside its
// memory, and nothing read the first one before. Both surfaces are linear, in USER_RW_UNCACHE memory mapped
// for GPU reads and writes. The big one is 256x256 pixels of A8B8G8R8, the small one 64x64 pixels with a
// stride of 64.
// A round uses memory that nothing used before. A scene clears the big surface to one color and the next
// clears the small one to another, with no wait between them. After sceGxmFinish the test counts the pixels
// of the small surface that hold the second color, and the pixels around it that hold the first.
// The cases, of 8 rounds each, print the sums:
// - middle: the small surface is A8B8G8R8 and starts in the middle of the big one's memory
// - start: the small surface is A8B8G8R8 and starts where the big one does
// - format: the small surface is R5G6B5, with all bits set, and starts where the big one does
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define BIG_SIZE 256u
#define BIG_PIXELS (BIG_SIZE * BIG_SIZE)
#define SMALL_SIZE 64u
#define SMALL_PIXELS (SMALL_SIZE * SMALL_SIZE)
#define ROUNDS 8
#define BIG_COLOR(round) (0xFF000000u | ((round) + 1) * 0x10u)
#define SMALL_COLOR(round) (0xFF000000u | ((round) + 1) * 0x1000u)
#define WHITE 0xFFFFFFFFu

static SceGxmRenderTarget *big_target, *small_target;

// Clears a square linear surface at memory to color in a scene, without waiting for it. Returns the first
// error or 0.
static int clear_surface(SceGxmRenderTarget *target, volatile unsigned int *memory, SceGxmColorFormat format,
                         unsigned int size, unsigned int color) {
    const float half = size / 2.0f;
    const float matrix[16] = {
        1.0f / half, 0, 0, 0, 0, -1.0f / half, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
    };
    SceGxmColorSurface surface;
    int result = sceGxmColorSurfaceInit(&surface, format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                        SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, size,
                                        size, size, (void *)memory);
    if (result < 0)
        return result;
    result = sceGxmBeginScene(render_context, 0, target, NULL, NULL, NULL, &surface, NULL);
    if (result < 0)
        return result;
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, half, half, half, -half, 0.0f, 1.0f);
    render_set_transform(matrix);
    render_clear(color);
    return sceGxmEndScene(render_context, NULL, NULL);
}

static unsigned int count_color(const volatile unsigned int *memory, unsigned int words, unsigned int color) {
    unsigned int count = 0;
    for (unsigned int i = 0; i < words; i++)
        count += memory[i] == color;
    return count;
}

// Runs the rounds of a case with the small surface start words after the big one. It covers small_words.
static void run_case(const char *name, unsigned int start, SceGxmColorFormat format, unsigned int small_words) {
    int error = 0;
    volatile unsigned int *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, ROUNDS * BIG_PIXELS * 4, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }

    unsigned int small_pixels = 0, big_pixels = 0;
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        volatile unsigned int *big = memory + round * BIG_PIXELS;
        const unsigned int small_color = format == SCE_GXM_COLOR_FORMAT_A8B8G8R8 ? SMALL_COLOR(round) : WHITE;
        error = clear_surface(big_target, big, SCE_GXM_COLOR_FORMAT_A8B8G8R8, BIG_SIZE, BIG_COLOR(round));
        if (error == 0)
            error = clear_surface(small_target, big + start, format, SMALL_SIZE, small_color);
        sceGxmFinish(render_context);
        // The pixels around the small surface first, since a read of it may store both
        big_pixels += count_color(big, start, BIG_COLOR(round));
        big_pixels += count_color(big + start + small_words, BIG_PIXELS - start - small_words, BIG_COLOR(round));
        small_pixels += count_color(big + start, small_words, small_color);
    }
    PRINTF(error, "%s: scenes", name);
    PRINTF(big_pixels, "%s: words of the big surface around the small one", name);
    PRINTF(small_pixels, "%s: words of the small surface", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int created = render_create_target(BIG_SIZE, BIG_SIZE, &big_target);
    if (created >= 0)
        created = render_create_target(SMALL_SIZE, SMALL_SIZE, &small_target);
    PRINT("create the render targets", created);
    if (created < 0)
        test_exit();

    run_case("middle", BIG_PIXELS / 2, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SMALL_PIXELS);
    run_case("start", 0, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SMALL_PIXELS);
    run_case("format", 0, SCE_GXM_COLOR_FORMAT_R5G6B5, SMALL_PIXELS / 2);
    test_exit();
    return 0;
}
