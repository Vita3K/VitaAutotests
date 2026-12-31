// Checks that all draws of a scene arrive when it is flushed with sceGxmMidSceneFlush() after each of them, also in a
// frame with more flushes than the frames before it had. The scene ends right after the last flush.
// Each frame has one scene on the same render target, which is made for one scene per frame. The target has 64 by 64
// pixels, and the color surface is linear A8B8G8R8 and white before each scene. Draw i fills the cell i of 8 by 8
// pixels with a color that the draws before and after it don't have. After the scene the test waits until the GPU is
// done and looks at the pixels. Then an entry for the display queue ends the frame.
// There are three frames with 3 draws, one with 4, three with 3, one with 8, three with 3, one with 16 and again three
// with 3. That is done three times:
// - "notified": each flush has the next value for a notification
// - "not notified": no flush has a notification
// - "mixed": the first flush of a scene and every second one after it have one
// For each frame the test prints the first error, with -1 for a notification without its last value, and how many of
// the 4096 pixels are wrong, in the cells of its draws or in the ones that have to stay white.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define CELL 8
#define WHITE 0xFFFFFFFFu
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static const struct {
    const char *name;
    // Which flushes have a notification: 0 for none, 1 for all, 2 for every second one
    int notified;
} kinds[] = { { "notified", 1 }, { "not notified", 0 }, { "mixed", 2 } };

static const int frame_draws[] = { 3, 3, 3, 4, 3, 3, 3, 8, 3, 3, 3, 16, 3, 3, 3 };
static const unsigned int colors[] = { 0xFF0000FF, 0xFF00FF00, 0xFFFF0000, 0xFF00FFFF, 0xFFFF00FF, 0xFFFFFF00 };

static volatile unsigned int *pixels;
static SceGxmColorSurface color;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static SceGxmNotification notification;
static SceGxmSyncObject *syncs[2];

static void no_display(void) {
}

static int draw_scene(int draws, int notified) {
    int error = render_begin_surface(target, NULL, &color, NULL, SIZE, SIZE);
    for (int i = 0; i < draws && error == 0; i++) {
        const int x = i * CELL % SIZE, y = i * CELL / SIZE * CELL;
        render_rect(program, x, y, x + CELL, y + CELL, 0.5f, colors[i % COUNT(colors)]);
        const int notify = notified != 0 && i % notified == 0;
        if (notify)
            notification.value++;
        error = sceGxmMidSceneFlush(render_context, 0, NULL, notify ? &notification : NULL);
    }
    const int ended = render_end_surface();
    if (error == 0)
        error = ended;
    return error == 0 && *notification.address != notification.value ? -1 : error;
}

static int count_wrong_pixels(int draws) {
    int wrong = 0;
    for (int i = 0; i < SIZE * SIZE; i++) {
        const int cell = i / SIZE / CELL * (SIZE / CELL) + i % SIZE / CELL;
        wrong += pixels[i] != (cell < draws ? colors[cell % COUNT(colors)] : WHITE);
    }
    return wrong;
}

static int end_frame(int frame) {
    static const char data[RENDER_DISPLAY_DATA_SIZE];
    const int error = sceGxmDisplayQueueAddEntry(syncs[frame & 1], syncs[~frame & 1], data);
    return error != 0 ? error : sceGxmDisplayQueueFinish();
}

int main(void) {
    PRINT_NEEDED(render_init(), "set up rendering");
    render_set_display_callback(no_display);
    int error = 0;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SIZE * SIZE * 4, &error);
    PRINT_NEEDED(error, "allocate the surface");
    PRINT_NEEDED(sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                        SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                        SIZE, SIZE, (void *)pixels),
                 "init the color surface");
    PRINT_NEEDED(render_create_target(SIZE, SIZE, &target), "create the render target");
    program = render_color_program(NULL);
    PRINT_NEEDED(program == NULL ? -1 : 0, "make the color program");
    notification.address = sceGxmGetNotificationRegion();
    PRINT_NEEDED(notification.address == NULL ? -1 : 0, "get the notifications");
    *notification.address = 0;
    PRINT_NEEDED(sceGxmSyncObjectCreate(&syncs[0]), "create a sync object");
    PRINT_NEEDED(sceGxmSyncObjectCreate(&syncs[1]), "create another sync object");

    for (unsigned int kind = 0; kind < COUNT(kinds); kind++) {
        const char *const name = kinds[kind].name;
        for (unsigned int frame = 0; frame < COUNT(frame_draws); frame++) {
            const int draws = frame_draws[frame];
            for (int i = 0; i < SIZE * SIZE; i++)
                pixels[i] = WHITE;
            PRINTF(draw_scene(draws, kinds[kind].notified), "%s, frame %d with %d draws: first error", name, frame,
                   draws);
            PRINTF(count_wrong_pixels(draws), "%s, frame %d with %d draws: wrong pixels", name, frame, draws);
            PRINT_NEEDED(end_frame(frame), "%s, frame %d with %d draws: end the frame", name, frame, draws);
        }
    }

    test_exit();
    return 0;
}
