// Checks that a surface's pixels are in memory for the CPU's first read of it when the GPU used the memory right
// next to it, in the same 4 KiB page. Both surfaces are 64x60 pixels, A8B8G8R8 linear, so the first ends inside a
// page and the second starts right after it. They are in USER_RW_UNCACHE memory mapped for GPU reads and writes.
// A round uses memory that nothing used before. A scene clears a surface to its color, and the test waits with
// sceGxmFinish, and with sceGxmTransferFinish after a transfer, before the CPU reads. Then it counts the pixels of
// the second surface that hold its color, and then those of the first one.
// The cases run 8 rounds each and print the sums:
// - copy: a scene on each surface, then a transfer copies the first one somewhere else
// - fill: a scene on each surface, then a transfer fills 64 pixels right after the second one
// - read before: a scene on the first surface and a CPU read of it, then a scene on the first and one on the second
// - read before, other order: the same, but the last scene is the one on the first surface
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 64u
#define HEIGHT 60u
#define PIXELS (WIDTH * HEIGHT)
// Both surfaces with the pixels the fill writes, and the copy, in 16 KiB each
#define COPY_WORDS (8 * 1024u)
#define ROUND_WORDS (12 * 1024u)
#define ROUNDS 8
#define FIRST_COLOR(round) (0xFF000000u | ((round) + 1) * 0x100u)
#define SECOND_COLOR(round) (0xFF000000u | ((round) + 1) * 0x10000u)
#define FORMAT SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR
#define LINEAR SCE_GXM_TRANSFER_LINEAR

enum use { USE_COPY, USE_FILL, USE_READ, USE_READ_REVERSED };

static SceGxmRenderTarget *target;

static int clear_surface(volatile unsigned int *pixels, unsigned int color) {
    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH,
                                       HEIGHT, WIDTH, (void *)pixels);
    if (error == 0)
        error = sceGxmBeginScene(render_context, 0, target, NULL, NULL, NULL, &surface, NULL);
    if (error != 0)
        return error;
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, WIDTH / 2.0f, WIDTH / 2.0f, HEIGHT / 2.0f, -(HEIGHT / 2.0f), 0.0f, 1.0f);
    const float matrix[16] = {
        2.0f / WIDTH, 0, 0, 0, 0, -2.0f / HEIGHT, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
    };
    render_set_transform(matrix);
    render_clear(color);
    return sceGxmEndScene(render_context, NULL, NULL);
}

static void run_case(const char *name, enum use use) {
    int error = 0;
    volatile unsigned int *memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, ROUNDS * ROUND_WORDS * 4, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }

    unsigned int first_pixels = 0, second_pixels = 0, first_words = 0;
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        volatile unsigned int *first = memory + round * ROUND_WORDS;
        volatile unsigned int *second = first + PIXELS;
        if (use == USE_READ || use == USE_READ_REVERSED) {
            error = clear_surface(first, SECOND_COLOR(round));
            sceGxmFinish(render_context);
            first_words += first[0] == SECOND_COLOR(round);
        }
        if (error == 0 && use == USE_READ_REVERSED)
            error = clear_surface(second, SECOND_COLOR(round));
        if (error == 0)
            error = clear_surface(first, FIRST_COLOR(round));
        if (error == 0 && use != USE_READ_REVERSED)
            error = clear_surface(second, SECOND_COLOR(round));
        sceGxmFinish(render_context);

        if (error == 0 && use == USE_COPY)
            error = sceGxmTransferCopy(WIDTH, HEIGHT, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE, FORMAT, LINEAR,
                                       (const void *)first, 0, 0, WIDTH * 4, FORMAT, LINEAR,
                                       (void *)(first + COPY_WORDS), 0, 0, WIDTH * 4, NULL, 0, NULL);
        if (error == 0 && use == USE_FILL)
            error = sceGxmTransferFill(FIRST_COLOR(round), FORMAT, (void *)(second + PIXELS), 0, 0, WIDTH, 1, WIDTH * 4,
                                       NULL, 0, NULL);
        sceGxmTransferFinish();

        for (unsigned int i = 0; i < PIXELS; i++)
            second_pixels += second[i] == SECOND_COLOR(round);
        for (unsigned int i = 0; i < PIXELS; i++)
            first_pixels += first[i] == FIRST_COLOR(round);
    }
    PRINTF(error, "%s: scenes and transfers", name);
    if (use == USE_READ || use == USE_READ_REVERSED)
        PRINTF(first_words, "%s: right words in the first read", name);
    PRINTF(second_pixels, "%s: pixels of the second surface", name);
    PRINTF(first_pixels, "%s: pixels of the first surface", name);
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

    run_case("copy", USE_COPY);
    run_case("fill", USE_FILL);
    run_case("read before", USE_READ);
    run_case("read before, other order", USE_READ_REVERSED);
    test_exit();
    return 0;
}
