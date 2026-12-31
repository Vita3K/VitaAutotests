// Checks that a scene goes on in all of its target after sceGxmMidSceneFlush(), and that it keeps its depths, for each
// multisample mode.
// The render target has 64 by 64 pixels. The color surface is linear A8B8G8R8 and has a pixel for each sample, or one
// for each pixel of the target when the scene downscales. The depth stencil surface is linear DF32 with a depth for
// each sample, and is neither loaded nor stored.
// Draw i of a scene, from 0 to 3, covers the rows from 0 to 16 * i + 15 of the target at the depth 0.2 * (i + 1), and
// each draw has its own color. The depth test only lets the nearer one pass, so a draw can only reach the 16 rows that
// the draws before it don't cover.
// Each mode has two scenes with different colors, and the surface is white before each of them:
// - "flushed": the scene is flushed after each draw but the last one, each time with the next value for a notification
// - "next scene": a scene on the same target without a flush
// For each scene the test prints the first error, for the first one the value of the notification when the GPU is done,
// and how many pixels of the 16 rows of each draw have its color.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define TARGET 64
#define DRAWS 4
#define DRAW_ROWS (TARGET / DRAWS)
// Of a surface with 4 samples for each pixel
#define MAX_SIZE (2 * TARGET)
#define SURFACE_BYTES (MAX_SIZE * MAX_SIZE * 4)
#define WHITE 0xFFFFFFFFu
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static const struct {
    const char *name;
    SceGxmMultisampleMode multisample;
    SceGxmColorSurfaceScaleMode scale;
    // Pixels of the surface for each pixel of the target, in x and in y
    int factor;
} modes[] = {
    { "1x", SCE_GXM_MULTISAMPLE_NONE, SCE_GXM_COLOR_SURFACE_SCALE_NONE, 1 },
    { "2x downscale", SCE_GXM_MULTISAMPLE_2X, SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE, 1 },
    { "4x", SCE_GXM_MULTISAMPLE_4X, SCE_GXM_COLOR_SURFACE_SCALE_NONE, 2 },
    { "4x downscale", SCE_GXM_MULTISAMPLE_4X, SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE, 1 },
};

enum { FLUSHED, NEXT_SCENE, SCENES };

static const char *const scene_names[SCENES] = { "flushed", "next scene" };
static const unsigned int colors[SCENES][DRAWS] = {
    { 0xFF0000FF, 0xFF00FF00, 0xFFFF0000, 0xFF00FFFF },
    { 0xFF000080, 0xFF008000, 0xFF800000, 0xFF008080 },
};

static volatile unsigned int *pixels;
static SceGxmDepthStencilSurface depth;
static SceGxmNotification notification;

static int draw_scene(int scene, const SceGxmColorSurface *color, SceGxmRenderTarget *target,
                      SceGxmFragmentProgram *program) {
    int error = render_begin_surface(target, NULL, color, &depth, TARGET, TARGET);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_LESS);
    for (int i = 0; i < DRAWS && error == 0; i++) {
        render_rect(program, 0, 0, TARGET, DRAW_ROWS * (i + 1), 0.2f * (i + 1), colors[scene][i]);
        if (scene == FLUSHED && i < DRAWS - 1) {
            notification.value = i + 1;
            error = sceGxmMidSceneFlush(render_context, 0, NULL, &notification);
        }
    }
    const int ended = render_end_surface();
    return error != 0 ? error : ended;
}

static void run_mode(int mode) {
    const char *const name = modes[mode].name;
    const int size = TARGET * modes[mode].factor;
    SceGxmRenderTarget *target;
    SceGxmColorSurface color;
    int error = 0;
    PRINT_NEEDED(render_create_target_multisample(TARGET, TARGET, modes[mode].multisample, &target),
                 "%s: create the render target", name);
    SceGxmFragmentProgram *const program = render_color_program_multisample(NULL, modes[mode].multisample, &error);
    PRINT_NEEDED(error, "%s: make the color program", name);
    PRINT_NEEDED(sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                        modes[mode].scale, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, size, size, size,
                                        (void *)pixels),
                 "%s: init the color surface", name);

    for (int scene = 0; scene < SCENES; scene++) {
        for (int i = 0; i < size * size; i++)
            pixels[i] = WHITE;
        *notification.address = 0;
        PRINTF(draw_scene(scene, &color, target, program), "%s, %s: first error", name, scene_names[scene]);
        if (scene == FLUSHED)
            PRINTF(*notification.address, "%s, %s: notification", name, scene_names[scene]);
        const int draw_pixels = size * size / DRAWS;
        for (int i = 0; i < DRAWS; i++) {
            int right = 0;
            for (int j = 0; j < draw_pixels; j++)
                right += pixels[i * draw_pixels + j] == colors[scene][i];
            PRINTF(right, "%s, %s: right pixels of draw %d", name, scene_names[scene], i);
        }
    }
}

int main(void) {
    PRINT_NEEDED(render_init(), "set up rendering");
    int error = 0;
    char *const memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 2 * SURFACE_BYTES, &error);
    PRINT_NEEDED(error, "allocate the surfaces");
    pixels = (volatile unsigned int *)memory;
    PRINT_NEEDED(sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                               SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, MAX_SIZE, memory + SURFACE_BYTES,
                                               NULL),
                 "init the depth surface");
    notification.address = sceGxmGetNotificationRegion();
    PRINT_NEEDED(notification.address == NULL ? -1 : 0, "get the notifications");

    for (unsigned int mode = 0; mode < COUNT(modes); mode++)
        run_mode(mode);

    test_exit();
    return 0;
}
