// Checks that a scene's pixels stay in memory when the scene before it drew to a surface around its own.
// The big surface is 1024x1024 pixels, tiled. The small one is 64x64 pixels, linear, and starts in the
// middle of the big one's memory. Both are A8B8G8R8, in USER_RW_UNCACHE memory mapped for GPU reads and
// writes. The CPU reads each of them after a scene of its own first.
// Then a scene clears the big surface to one color and the next clears the small one to another, with no
// wait between them. After sceGxmFinish the test counts the pixels of the small surface that hold the
// second color, and the pixels around it that hold the first. It runs 8 times, each with two colors that
// weren't used before, and prints the sums.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define BIG_SIZE 1024u
#define BIG_PIXELS (BIG_SIZE * BIG_SIZE)
#define SMALL_SIZE 64u
#define SMALL_PIXELS (SMALL_SIZE * SMALL_SIZE)
#define SMALL_START (BIG_PIXELS / 2)
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define ROUNDS 8
#define BIG_COLOR(round) (0xFF000000u | ((round) + 1) * 0x10u)
#define SMALL_COLOR(round) (0xFF000000u | ((round) + 1) * 0x1000u)

// Clears a square surface at memory to color in a scene, without waiting for it. Returns the first
// error or 0.
static int clear_surface(SceGxmRenderTarget *target, volatile unsigned int *memory, SceGxmColorSurfaceType type,
                         unsigned int size, unsigned int color) {
    const float half = size / 2.0f;
    const float matrix[16] = {
        1.0f / half, 0, 0, 0, 0, -1.0f / half, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
    };
    SceGxmColorSurface surface;
    int result = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, type, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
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

static unsigned int count_color(const volatile unsigned int *memory, unsigned int pixels, unsigned int color) {
    unsigned int count = 0;
    for (unsigned int i = 0; i < pixels; i++)
        count += memory[i] == color;
    return count;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    SceGxmRenderTarget *big_target, *small_target;
    int created = render_create_target(BIG_SIZE, BIG_SIZE, &big_target);
    if (created >= 0)
        created = render_create_target(SMALL_SIZE, SMALL_SIZE, &small_target);
    PRINT("create the render targets", created);
    int memory_error = 0;
    volatile unsigned int *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BIG_PIXELS * 4, &memory_error);
    PRINT("allocate memory", memory_error);
    if (created < 0 || memory == NULL)
        test_exit();
    volatile unsigned int *small = memory + SMALL_START;

    int error = clear_surface(big_target, memory, SCE_GXM_COLOR_SURFACE_TILED, BIG_SIZE, RED);
    sceGxmFinish(render_context);
    const unsigned int big_alone = count_color(memory, BIG_PIXELS, RED);
    if (error == 0)
        error = clear_surface(small_target, small, SCE_GXM_COLOR_SURFACE_LINEAR, SMALL_SIZE, GREEN);
    sceGxmFinish(render_context);
    const unsigned int small_alone = count_color(small, SMALL_PIXELS, GREEN);

    unsigned int small_pixels = 0, big_pixels = 0;
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        error = clear_surface(big_target, memory, SCE_GXM_COLOR_SURFACE_TILED, BIG_SIZE, BIG_COLOR(round));
        if (error == 0)
            error = clear_surface(small_target, small, SCE_GXM_COLOR_SURFACE_LINEAR, SMALL_SIZE, SMALL_COLOR(round));
        sceGxmFinish(render_context);
        small_pixels += count_color(small, SMALL_PIXELS, SMALL_COLOR(round));
        big_pixels += count_color(memory, BIG_PIXELS, BIG_COLOR(round));
    }
    PRINT("scenes", error);
    PRINT("pixels of the big surface alone", big_alone);
    PRINT("pixels of the small surface alone", small_alone);
    PRINT("pixels of the small surface after both scenes", small_pixels);
    PRINT("pixels of the big surface around it", big_pixels);
    test_exit();
    return 0;
}
