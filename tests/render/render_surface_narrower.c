// Checks that a surface's pixels stay in memory when the next scene draws to a narrower surface in the same
// rows of memory, and nothing read the first one before. The wide surface is 64x64 pixels of A8B8G8R8. The
// narrow one starts at the same address, has the same bytes from one row to the next and covers the first
// part of each row. They are in USER_RW_UNCACHE memory mapped for GPU reads and writes.
// A round uses memory that nothing used before. A scene clears the wide surface to one color and the next
// clears the narrow one to another, with no wait between them. After sceGxmFinish the test counts the pixels
// next to the narrow surface that hold the first color, and then its words that hold the second.
// The cases, of 8 rounds each, print the sums:
// - linear: both are linear, the narrow one is 32x64 pixels of A8B8G8R8
// - format: both are linear, the narrow one is 64x64 pixels of R5G6B5 with a stride of 128, with all bits set
// - tiled: both are tiled, the narrow one is 32x64 pixels of A8B8G8R8
// - part of a tile: both are tiled, the narrow one is 40x64 pixels of A8B8G8R8
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define TILE_SIZE 32u
#define TILE_PIXELS (TILE_SIZE * TILE_SIZE)
#define PART_WIDTH 40u
#define ROUNDS 8
#define WIDE_COLOR(round) (0xFF000000u | ((round) + 1) * 0x10u)
#define NARROW_COLOR(round) (0xFF000000u | ((round) + 1) * 0x1000u)
#define WHITE 0xFFFFFFFFu

static SceGxmRenderTarget *wide_target, *narrow_target, *part_target;

// Clears a surface at memory to color in a scene, without waiting for it.
// Returns the first error or 0.
static int clear_surface(SceGxmRenderTarget *target, volatile unsigned int *memory, SceGxmColorFormat format,
                         SceGxmColorSurfaceType type, unsigned int width, unsigned int stride, unsigned int color) {
    const float half_width = width / 2.0f, half_height = SIZE / 2.0f;
    const float matrix[16] = {
        1.0f / half_width, 0, 0, 0, 0, -1.0f / half_height, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
    };
    SceGxmColorSurface surface;
    int result = sceGxmColorSurfaceInit(&surface, format, type, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                        SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width, SIZE, stride, (void *)memory);
    if (result < 0)
        return result;
    result = sceGxmBeginScene(render_context, 0, target, NULL, NULL, NULL, &surface, NULL);
    if (result < 0)
        return result;
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, half_width, half_width, half_height, -half_height, 0.0f, 1.0f);
    render_set_transform(matrix);
    render_clear(color);
    return sceGxmEndScene(render_context, NULL, NULL);
}

// The column of the wide surface a word is in
static unsigned int get_column(unsigned int word, int tiled) {
    return tiled ? (word / TILE_PIXELS) % 2 * TILE_SIZE + word % TILE_SIZE : word % SIZE;
}

static void run_case(const char *name, SceGxmColorFormat format, SceGxmColorSurfaceType type, unsigned int width,
                     unsigned int stride) {
    int error = 0;
    volatile unsigned int *memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, ROUNDS * PIXELS * 4, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }

    SceGxmRenderTarget *target = width == SIZE ? wide_target : width == PART_WIDTH ? part_target : narrow_target;
    // The first column the narrow surface does not cover, half the width when its pixels are half as big
    const unsigned int first_column = width == PART_WIDTH ? PART_WIDTH : SIZE / 2;
    const int tiled = type == SCE_GXM_COLOR_SURFACE_TILED;
    unsigned int left = 0, right = 0;
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        volatile unsigned int *words = memory + round * PIXELS;
        const unsigned int color = format == SCE_GXM_COLOR_FORMAT_A8B8G8R8 ? NARROW_COLOR(round) : WHITE;
        error = clear_surface(wide_target, words, SCE_GXM_COLOR_FORMAT_A8B8G8R8, type, SIZE, SIZE, WIDE_COLOR(round));
        if (error == 0)
            error = clear_surface(target, words, format, type, width, stride, color);
        sceGxmFinish(render_context);
        // The pixels next to it first, since a read of the narrow surface may store both
        for (unsigned int i = 0; i < PIXELS; i++)
            right += get_column(i, tiled) >= first_column && words[i] == WIDE_COLOR(round);
        for (unsigned int i = 0; i < PIXELS; i++)
            left += get_column(i, tiled) < first_column && words[i] == color;
    }
    PRINTF(error, "%s: scenes", name);
    PRINTF(right, "%s: words of the wide surface next to the narrow one", name);
    PRINTF(left, "%s: words of the narrow surface", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int created = render_create_target(SIZE, SIZE, &wide_target);
    if (created >= 0)
        created = render_create_target(SIZE / 2, SIZE, &narrow_target);
    if (created >= 0)
        created = render_create_target(PART_WIDTH, SIZE, &part_target);
    PRINT("create the render targets", created);
    if (created < 0)
        test_exit();

    run_case("linear", SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, SIZE / 2, SIZE);
    run_case("format", SCE_GXM_COLOR_FORMAT_R5G6B5, SCE_GXM_COLOR_SURFACE_LINEAR, SIZE, SIZE * 2);
    run_case("tiled", SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_TILED, SIZE / 2, SIZE);
    run_case("part of a tile", SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_TILED, PART_WIDTH, SIZE);
    test_exit();
    return 0;
}
