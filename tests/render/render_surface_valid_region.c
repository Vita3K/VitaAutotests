// Checks which pixels of a color surface a scene with a valid region writes, with and without multisampling.
// The render targets have 128 by 128 pixels. The surfaces are A8B8G8R8, linear, in USER_RW_UNCACHE memory that is new
// for each case, and have a pixel for each sample, or one for each pixel of the target if the scene downscales. A
// scene with 2x multisampling has to downscale. The valid region has 64 by 32 pixels of the target and starts at
// (0, 0).
// A scene draws green over all of the target, also outside of its region, so it writes the pixels in the region. All
// others have to stay as they were in memory:
// - "after the CPU": the CPU fills the memory with white before the scene
// - "after a scene": then a scene without a valid region draws red over all of it first, and nothing reads it before
//   the scene with the region is done
// Each scene is waited for. Then the CPU counts the green pixels in the region, and the pixels outside of it that are
// as they were.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define TARGET 128
#define REGION_WIDTH 64
#define REGION_HEIGHT 32
#define MAX_PIXELS (2 * TARGET * 2 * TARGET)
#define WHITE 0xFFFFFFFFu
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define ROUNDS 2
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

#define DOWNSCALE SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE
#define NONE SCE_GXM_COLOR_SURFACE_SCALE_NONE

static const struct {
    const char *name;
    SceGxmMultisampleMode multisample;
    SceGxmColorSurfaceScaleMode scale;
    // Pixels of the surface for each one of the target
    int scale_x, scale_y;
} cases[] = {
    { "1x", SCE_GXM_MULTISAMPLE_NONE, NONE, 1, 1 },
    { "4x", SCE_GXM_MULTISAMPLE_4X, NONE, 2, 2 },
    { "2x downscale", SCE_GXM_MULTISAMPLE_2X, DOWNSCALE, 1, 1 },
    { "4x downscale", SCE_GXM_MULTISAMPLE_4X, DOWNSCALE, 1, 1 },
};

static SceGxmRenderTarget *targets[COUNT(cases)];
static SceGxmFragmentProgram *programs[COUNT(cases)];

static int run_scene(int index, const SceGxmValidRegion *region, unsigned int color_value,
                     volatile unsigned int *memory) {
    const int width = TARGET * cases[index].scale_x, height = TARGET * cases[index].scale_y;
    SceGxmColorSurface color;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       cases[index].scale, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width, height, width,
                                       (void *)memory);
    if (error < 0)
        return error;
    error = render_begin_surface(targets[index], region, &color, NULL, TARGET, TARGET);
    if (error < 0) {
        // This clears the error for the next scene
        render_end_surface();
        return error;
    }
    render_rect(programs[index], 0, 0, TARGET, TARGET, 0.5f, color_value);
    return render_end_surface();
}

static void run_case(int index, int after_scene, volatile unsigned int *memory) {
    static const SceGxmValidRegion region = { REGION_WIDTH - 1, REGION_HEIGHT - 1 };
    const char *before = after_scene ? "after a scene" : "after the CPU";
    const int width = TARGET * cases[index].scale_x, height = TARGET * cases[index].scale_y;
    for (int i = 0; i < width * height; i++)
        memory[i] = WHITE;
    int error = after_scene ? run_scene(index, NULL, RED, memory) : 0;
    if (error == 0)
        error = run_scene(index, &region, GREEN, memory);
    PRINTF(error, "%s, %s: scenes", cases[index].name, before);
    if (error < 0)
        return;
    int green = 0, kept = 0;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            const unsigned int pixel = memory[y * width + x];
            if (x < REGION_WIDTH * cases[index].scale_x && y < REGION_HEIGHT * cases[index].scale_y)
                green += pixel == GREEN;
            else
                kept += pixel == (after_scene ? RED : WHITE);
        }
    }
    PRINTF(green, "%s, %s: green pixels in the region", cases[index].name, before);
    PRINTF(kept, "%s, %s: pixels outside of it as before", cases[index].name, before);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    for (unsigned int i = 0; i < COUNT(cases) && error == 0; i++) {
        error = render_create_target_multisample(TARGET, TARGET, cases[i].multisample, &targets[i]);
        if (error == 0)
            programs[i] = render_color_program_multisample(NULL, cases[i].multisample, &error);
    }
    PRINT("create the render targets and programs", error);
    if (error < 0)
        test_exit();
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          ROUNDS * COUNT(cases) * MAX_PIXELS * 4, &error);
    PRINT("allocate the memory", error);
    if (memory == NULL)
        test_exit();

    for (int round = 0; round < ROUNDS; round++)
        for (unsigned int i = 0; i < COUNT(cases); i++)
            run_case(i, round, memory + (round * COUNT(cases) + i) * MAX_PIXELS);
    test_exit();
    return 0;
}
