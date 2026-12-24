// Checks that a surface's pixels are in memory for the CPU's first read of it when the CPU used the memory
// right after the surface before. The surface is 64x60 pixels, A8B8G8R8 linear, so it ends inside a 4 KiB
// page. It is in USER_RW_UNCACHE memory mapped for GPU reads and writes.
// A round uses memory that nothing used before. Scenes clear the surface to a color each. After every scene
// sceGxmFinish returns and the CPU writes or reads the word right after the surface. Then the test counts
// the pixels of the surface that hold the color of the last scene, and checks the word after it.
// The cases run 8 rounds each and print the sums:
// - write: three scenes, and a write of the scene's color after each
// - read: one scene, and a read after it, which gets 0
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 64u
#define HEIGHT 60u
#define PIXELS (WIDTH * HEIGHT)
#define ROUND_WORDS (WIDTH * WIDTH)
#define ROUNDS 8
#define COLOR(round, scene) (0xFF000000u | ((round) + 1) * 0x100u | ((scene) + 1))

static SceGxmRenderTarget *target;

static void run_case(const char *name, unsigned int scenes, int write) {
    int error = 0;
    volatile unsigned int *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, ROUNDS * ROUND_WORDS * 4, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }

    unsigned int pixels = 0, words_after = 0;
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        volatile unsigned int *pixel = memory + round * ROUND_WORDS;
        unsigned int last_word = 0;
        pixel[PIXELS] = 0;
        SceGxmColorSurface surface;
        error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH,
                                       HEIGHT, WIDTH, (void *)pixel);
        for (unsigned int scene = 0; scene < scenes && error == 0; scene++) {
            error = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
            if (error == 0) {
                render_clear(COLOR(round, scene));
                error = render_end_surface();
            }
            if (write)
                pixel[PIXELS] = COLOR(round, scene);
            last_word = pixel[PIXELS];
        }
        for (unsigned int i = 0; i < PIXELS; i++)
            pixels += pixel[i] == COLOR(round, scenes - 1);
        words_after += last_word == (write ? COLOR(round, scenes - 1) : 0);
    }
    PRINTF(error, "%s: scenes", name);
    PRINTF(pixels, "%s: pixels of the last scenes", name);
    PRINTF(words_after, "%s: words after the surfaces", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    if (created < 0)
        test_exit();

    run_case("write", 3, 1);
    run_case("read", 1, 0);
    test_exit();
    return 0;
}
