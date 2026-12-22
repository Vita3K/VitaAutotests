// Checks that a sync object can be destroyed when a display queue entry no longer waits for it, after a
// scene and a transfer used it one after the other, and that the next sync object starts unsignaled.
// The surfaces are 1024x1024 pixels, A8B8G8R8 linear, in USER_RW_UNCACHE memory mapped for GPU reads and
// writes. The CPU reads the first and the third surface after a scene of their own first, and the
// second one only at the end.
// In a round:
// - a scene clears the first surface, and sceGxmTransferFill fills its first 64x64 pixels and signals a
//   notification. The fragment transfer sync flags order them.
// - a scene with a new sync object draws 64 full rectangles over the second surface
// - when the wait for the notification returns, sceGxmTransferFill fills another block with the same
//   sync object
// - a display queue entry waits for the sync object, sceGxmDisplayQueueFinish returns, and the sync
//   object is destroyed
// - another sync object is created, and a scene with it draws 64 full rectangles over the third surface.
//   A display queue entry waits for it, and its callback counts the pixels of the third surface that
//   hold the color of the last rectangle.
// It runs 4 rounds, and prints the first error of all calls, how many pixels of the filled parts hold
// their colors, how many pixels the callbacks counted, and how many pixels of the second surface hold
// the last color.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define BIG_SIZE 1024u
#define BIG_PIXELS (BIG_SIZE * BIG_SIZE)
#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define ROUNDS 4
#define DRAWS 64
#define COLOR(round, step) (0xFF000000u | ((round) + 1) * 0x10u | ((step) + 1) * 0x10000u)
#define FORMAT SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR

static int first_error;

static void check(int result) {
    if (first_error == 0 && result < 0)
        first_error = result;
}

// Draws count full rectangles over the surface at memory in a scene, the last one with color
static void draw_scene(SceGxmRenderTarget *target, volatile unsigned int *memory, SceGxmSyncObject *sync, int count,
                       unsigned int color) {
    const float half = BIG_SIZE / 2.0f;
    const float matrix[16] = {
        1.0f / half, 0, 0, 0, 0, -1.0f / half, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
    };
    SceGxmColorSurface surface;
    check(sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, BIG_SIZE,
                                 BIG_SIZE, BIG_SIZE, (void *)memory));
    const int begin = sceGxmBeginScene(render_context, SCE_GXM_SCENE_FRAGMENT_TRANSFER_SYNC, target, NULL, NULL, sync,
                                       &surface, NULL);
    check(begin);
    if (begin < 0)
        return;
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, half, half, half, -half, 0.0f, 1.0f);
    render_set_transform(matrix);
    for (int i = count - 1; i >= 0; i--)
        render_clear(color ^ (unsigned int)i);
    check(sceGxmEndScene(render_context, NULL, NULL));
}

static void fill(volatile unsigned int *memory, unsigned int width, unsigned int color, SceGxmSyncObject *sync,
                 unsigned int flags, const SceGxmNotification *notification) {
    check(sceGxmTransferFill(color, FORMAT, (void *)memory, 0, 0, SIZE, SIZE, width * 4, sync, flags, notification));
}

// Counts the pixels of a width by height part of an image that hold color
static unsigned int count_color(const volatile unsigned int *memory, unsigned int width, unsigned int height,
                                unsigned int stride, unsigned int color) {
    unsigned int count = 0;
    for (unsigned int y = 0; y < height; y++) {
        for (unsigned int x = 0; x < width; x++)
            count += memory[y * stride + x] == color;
    }
    return count;
}

// Memory for surfaces, which ends the test when it can't be made
static volatile unsigned int *surface_memory(unsigned int size) {
    int error = 0;
    void *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }
    return memory;
}

static volatile unsigned int *shown;
static volatile unsigned int shown_color, shown_pixels;

static void do_nothing(void) {
}

static void count_shown(void) {
    shown_pixels += count_color(shown, BIG_SIZE, BIG_SIZE, BIG_SIZE, shown_color);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    SceGxmRenderTarget *target;
    const int created = render_create_target(BIG_SIZE, BIG_SIZE, &target);
    PRINT("create the render target", created);
    if (created < 0)
        test_exit();
    volatile unsigned int *first = surface_memory(BIG_PIXELS * 4);
    volatile unsigned int *second = surface_memory(BIG_PIXELS * 4);
    shown = surface_memory(BIG_PIXELS * 4);
    volatile unsigned int *block = surface_memory(PIXELS * 4);
    SceGxmSyncObject *old_sync = NULL;
    check(sceGxmSyncObjectCreate(&old_sync));

    static const unsigned char data[RENDER_DISPLAY_DATA_SIZE];
    render_set_display_callback(do_nothing);
    volatile unsigned int *notified = sceGxmGetNotificationRegion();
    *notified = 0;
    draw_scene(target, first, NULL, 1, 0xFFFFFFFFu);
    draw_scene(target, shown, NULL, 1, 0xFFFFFFFFu);
    sceGxmFinish(render_context);
    const unsigned int first_alone = count_color(first, BIG_SIZE, BIG_SIZE, BIG_SIZE, 0xFFFFFFFFu);
    const unsigned int third_alone = count_color(shown, BIG_SIZE, BIG_SIZE, BIG_SIZE, 0xFFFFFFFFu);

    unsigned int filled = 0;
    for (unsigned int round = 0; round < ROUNDS && first_error == 0; round++) {
        const SceGxmNotification notification = { notified, round + 1 };
        SceGxmSyncObject *sync = NULL, *next_sync = NULL;
        check(sceGxmSyncObjectCreate(&sync));
        draw_scene(target, first, NULL, 1, COLOR(round, 0));
        fill(first, BIG_SIZE, COLOR(round, 1), NULL, SCE_GXM_TRANSFER_FRAGMENT_SYNC, &notification);
        draw_scene(target, second, sync, DRAWS, COLOR(round, 2));
        // Without the fill nothing would signal the notification
        if (first_error != 0)
            break;
        check(sceGxmNotificationWait(&notification));
        fill(block, SIZE, COLOR(round, 3), sync, 0, NULL);
        check(sceGxmDisplayQueueAddEntry(old_sync, sync, data));
        check(sceGxmDisplayQueueFinish());
        check(sceGxmSyncObjectDestroy(sync));

        check(sceGxmSyncObjectCreate(&next_sync));
        shown_color = COLOR(round, 4);
        render_set_display_callback(count_shown);
        draw_scene(target, shown, next_sync, DRAWS, COLOR(round, 4));
        check(sceGxmDisplayQueueAddEntry(old_sync, next_sync, data));
        check(sceGxmDisplayQueueFinish());
        render_set_display_callback(do_nothing);
        sceGxmFinish(render_context);
        check(sceGxmTransferFinish());
        check(sceGxmSyncObjectDestroy(next_sync));
        filled += count_color(first, SIZE, SIZE, BIG_SIZE, COLOR(round, 1));
        filled += count_color(block, SIZE, SIZE, SIZE, COLOR(round, 3));
    }
    sceGxmFinish(render_context);
    sceGxmTransferFinish();
    check(sceGxmSyncObjectDestroy(old_sync));
    render_set_display_callback(NULL);
    PRINT("pixels of the first surface alone", first_alone);
    PRINT("pixels of the third surface alone", third_alone);
    PRINT("calls", first_error);
    PRINT("filled pixels", filled);
    PRINT("pixels the callbacks saw", shown_pixels);
    PRINT("pixels of the second surface", count_color(second, BIG_SIZE, BIG_SIZE, BIG_SIZE, COLOR(ROUNDS - 1, 2)));
    test_exit();
    return 0;
}
