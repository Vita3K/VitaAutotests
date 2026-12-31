// Checks that the visibility test goes on counting when a scene is flushed with sceGxmMidSceneFlush().
// The counters are 32 bit words in memory. Each of the four GPU cores has its own ones, and the test prints the sum of
// the four. Each scene draws four rectangles of 32 by 32 pixels, 0x400 samples, side by side into a linear A8B8G8R8
// surface of 128 by 32 pixels:
// - the first one counts in the counter "before", the second one in "both"
// - then the scene is flushed
// - the third one counts in "both" too, and the last one in "after"
// The scenes are not flushed, flushed without a notification, with one, with one that the test waits for before it goes
// on, and flushed twice. All counters are set to 0 before each scene. A first error of -1 is a notification that didn't
// come within 5 seconds.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 128
#define HEIGHT 32
#define COLOR_BYTES (WIDTH * HEIGHT * 4)
#define CORES 4
// Of each core
#define COUNTERS 16
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

enum { BEFORE, BOTH, AFTER, USED_COUNTERS };

static const char *const counter_names[USED_COUNTERS] = { "before", "both", "after" };

static const struct {
    const char *name;
    int flushes, notify, wait;
} scenes[] = {
    { "not flushed", 0, 0, 0 },
    { "flushed", 1, 0, 0 },
    { "flushed with a notification", 1, 1, 0 },
    { "flushed with a wait", 1, 1, 1 },
    { "flushed twice", 2, 1, 0 },
};

static volatile unsigned int *counters;
static SceGxmColorSurface color;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static SceGxmNotification notification;

static void draw(int index, int counter) {
    sceGxmSetFrontVisibilityTestIndex(render_context, counter);
    sceGxmSetFrontVisibilityTestOp(render_context, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    sceGxmSetFrontVisibilityTestEnable(render_context, SCE_GXM_VISIBILITY_TEST_ENABLED);
    render_rect(program, index * HEIGHT, 0, (index + 1) * HEIGHT, HEIGHT, 0.5f, 0xFF00FF00);
}

static int draw_scene(int scene) {
    int error = render_begin_surface(target, NULL, &color, NULL, WIDTH, HEIGHT);
    draw(0, BEFORE);
    draw(1, BOTH);
    for (int i = 0; i < scenes[scene].flushes && error == 0; i++) {
        if (scenes[scene].notify)
            notification.value++;
        error = sceGxmMidSceneFlush(render_context, 0, NULL, scenes[scene].notify ? &notification : NULL);
        if (error == 0 && scenes[scene].wait) {
            TEST_WAIT_FOR(*notification.address == notification.value);
            error = *notification.address == notification.value ? 0 : -1;
        }
    }
    draw(2, BOTH);
    draw(3, AFTER);
    const int ended = render_end_surface();
    return error != 0 ? error : ended;
}

int main(void) {
    PRINT_NEEDED(render_init(), "set up rendering");
    int error = 0;
    char *const memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                               COLOR_BYTES + CORES * COUNTERS * 4, &error);
    PRINT_NEEDED(error, "allocate the surface and the counters");
    counters = (volatile unsigned int *)(memory + COLOR_BYTES);
    PRINT_NEEDED(sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                        SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH,
                                        HEIGHT, WIDTH, memory),
                 "init the color surface");
    PRINT_NEEDED(render_create_target(WIDTH, HEIGHT, &target), "create the render target");
    program = render_color_program(NULL);
    PRINT_NEEDED(program == NULL ? -1 : 0, "make the color program");
    notification.address = sceGxmGetNotificationRegion();
    PRINT_NEEDED(notification.address == NULL ? -1 : 0, "get the notifications");
    *notification.address = 0;
    PRINT_NEEDED(sceGxmSetVisibilityBuffer(render_context, (void *)counters, COUNTERS * 4), "set the counters");

    for (unsigned int scene = 0; scene < COUNT(scenes); scene++) {
        for (int i = 0; i < CORES * COUNTERS; i++)
            counters[i] = 0;
        PRINTF(draw_scene(scene), "%s: first error", scenes[scene].name);
        for (int counter = 0; counter < USED_COUNTERS; counter++) {
            unsigned int sum = 0;
            for (int core = 0; core < CORES; core++)
                sum += counters[core * COUNTERS + counter];
            PRINTF(sum, "%s: %s", scenes[scene].name, counter_names[counter]);
        }
    }

    test_exit();
    return 0;
}
