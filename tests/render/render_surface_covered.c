// Checks that a surface's pixels are the ones in memory when they cover a smaller surface that the scene before
// drew to, and nothing read that one before. Both surfaces are linear A8B8G8R8, in USER_RW_UNCACHE memory
// mapped for GPU reads and writes. The big one is 256x256 pixels, the small one 64x64 pixels with a stride of 64.
// A round uses memory that nothing used before. A scene clears the small surface to one color and the next
// clears the big one to another, with no wait between them. After sceGxmFinish the test counts the pixels that
// hold the second color, first where the small surface is and then in the rest, or the other way around.
// The cases, of 8 rounds each, print the sums:
// - middle: the small surface starts in the middle of the big one's memory
// - start: the small surface starts where the big one does
#include <stdbool.h>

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
    int result =
        sceGxmColorSurfaceInit(&surface, format, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                               SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, size, size, size, (void *)memory);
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

// Runs the rounds of a case with the small surface start words after the big one
static void run_case(const char *name, unsigned int start, bool small_first) {
    int error = 0;
    volatile unsigned int *memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, ROUNDS * BIG_PIXELS * 4, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }

    unsigned int inside = 0, around = 0;
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        volatile unsigned int *big = memory + round * BIG_PIXELS;
        error = clear_surface(small_target, big + start, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SMALL_SIZE, SMALL_COLOR(round));
        if (error == 0)
            error = clear_surface(big_target, big, SCE_GXM_COLOR_FORMAT_A8B8G8R8, BIG_SIZE, BIG_COLOR(round));
        sceGxmFinish(render_context);
        if (small_first)
            inside += count_color(big + start, SMALL_PIXELS, BIG_COLOR(round));
        around += count_color(big, start, BIG_COLOR(round));
        around += count_color(big + start + SMALL_PIXELS, BIG_PIXELS - start - SMALL_PIXELS, BIG_COLOR(round));
        if (!small_first)
            inside += count_color(big + start, SMALL_PIXELS, BIG_COLOR(round));
    }
    const char *order = small_first ? "small surface read first" : "small surface read last";
    PRINTF(error, "%s, %s: scenes", name, order);
    PRINTF(inside, "%s, %s: pixels where the small surface is", name, order);
    PRINTF(around, "%s, %s: pixels around it", name, order);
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

    run_case("middle", BIG_PIXELS / 2, true);
    run_case("middle", BIG_PIXELS / 2, false);
    run_case("start", 0, true);
    run_case("start", 0, false);
    test_exit();
    return 0;
}
