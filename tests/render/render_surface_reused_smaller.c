// Checks the pixels of a scene on a surface that is a bit smaller than the one a scene before drew at the same
// address. Both are A8B8G8R8 linear with a stride of 96 pixels, in USER_RW_UNCACHE memory mapped for GPU reads and
// writes. A round uses memory that nothing used before. The first scene fills a 67x67 surface, the next one draws lines
// that are one pixel wide over a 64x64 surface, with no wait between them. Every line has its own color. After
// sceGxmFinish the CPU counts the pixels of the second surface that hold the color of their line, and the pixels of
// the first one next to it that still hold its color.
// The cases run 4 rounds each and print the sums:
// - columns: every line is a column
// - rows: every line is a row
#include <stdbool.h>

#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define BIG_SIZE 67u
#define SMALL_SIZE 64u
#define STRIDE 96u
#define ROUND_WORDS (STRIDE * BIG_SIZE)
#define ROUNDS 4
#define BIG_COLOR 0xFFFFFFFFu
#define LINE_COLOR(line) (0xFF000000u | ((line) + 1))

static SceGxmRenderTarget *big_target, *small_target;
// From pixels of the second surface to clip space
static const float small_matrix[16] = {
    2.0f / SMALL_SIZE, 0, 0, 0, 0, -2.0f / SMALL_SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
};

// Starts a scene on a square surface at memory. Returns the first error or 0.
static int begin_scene(SceGxmRenderTarget *target, volatile unsigned int *memory, unsigned int size) {
    const float half = size / 2.0f;
    SceGxmColorSurface surface;
    int result = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                        SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, size,
                                        size, STRIDE, (void *)memory);
    if (result < 0)
        return result;
    result = sceGxmBeginScene(render_context, 0, target, NULL, NULL, NULL, &surface, NULL);
    if (result < 0)
        return result;
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, half, half, half, -half, 0.0f, 1.0f);
    return 0;
}

static void run_case(const char *name, SceGxmFragmentProgram *fill, bool columns) {
    int error = 0;
    volatile unsigned int *memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, ROUNDS * ROUND_WORDS * 4, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }

    unsigned int right = 0, next_to_it = 0;
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        volatile unsigned int *words = memory + round * ROUND_WORDS;
        error = begin_scene(big_target, words, BIG_SIZE);
        if (error == 0) {
            render_clear(BIG_COLOR);
            error = sceGxmEndScene(render_context, NULL, NULL);
        }
        if (error == 0)
            error = begin_scene(small_target, words, SMALL_SIZE);
        if (error == 0) {
            render_set_transform(small_matrix);
            for (unsigned int line = 0; line < SMALL_SIZE; line++) {
                if (columns)
                    render_rect(fill, line, 0, line + 1, SMALL_SIZE, 0, LINE_COLOR(line));
                else
                    render_rect(fill, 0, line, SMALL_SIZE, line + 1, 0, LINE_COLOR(line));
            }
            error = sceGxmEndScene(render_context, NULL, NULL);
        }
        sceGxmFinish(render_context);
        // The pixels next to it first, since a read of the second surface may store both
        for (unsigned int y = 0; y < BIG_SIZE; y++) {
            for (unsigned int x = y < SMALL_SIZE ? SMALL_SIZE : 0; x < BIG_SIZE; x++)
                next_to_it += words[y * STRIDE + x] == BIG_COLOR;
        }
        for (unsigned int y = 0; y < SMALL_SIZE; y++) {
            for (unsigned int x = 0; x < SMALL_SIZE; x++)
                right += words[y * STRIDE + x] == LINE_COLOR(columns ? x : y);
        }
    }
    PRINTF(error, "%s: scenes", name);
    PRINTF(right, "%s: pixels with the color of their line", name);
    PRINTF(next_to_it, "%s: pixels of the first surface next to them", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(BIG_SIZE, BIG_SIZE, &big_target);
    if (error >= 0)
        error = render_create_target(SMALL_SIZE, SMALL_SIZE, &small_target);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    SceGxmFragmentProgram *fill = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the program", error);
    if (fill == NULL)
        test_exit();

    run_case("columns", fill, true);
    run_case("rows", fill, false);
    test_exit();
    return 0;
}
