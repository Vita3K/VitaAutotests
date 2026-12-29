// How many samples a draw with a visibility test counts. The counters are 32 bit words in memory. Each
// of the four GPU cores has its own ones, and which core draws which tile can change from run to run,
// so the test prints the sum of the four cores. A rectangle inside one tile is drawn by one core, so
// the cases with SCE_GXM_VISIBILITY_TEST_OP_SET stay in one tile, and their sum is 1 or 0.
// All rectangles are drawn into a linear A8B8G8R8 surface of 128 by 128 pixels with an S8D24 depth
// surface, at depth 0.5 with the depth function LESS. The left 32 by 64 pixels have depth 0.25.
// Scene 1, after all counters were set to 0:
// - one rectangle of 64 by 64, two of 32 by 32 in the same counter, one of 64 by 64 of which the left
//   half is behind the depth 0.25, one of 32 by 32 that is all behind it
// - one of 64 by 64 of which the right half is past the edge of the surface
// - one of 32 by 32 drawn twice, which counts what is drawn over later too
// - one drawn after the visibility test was disabled
// - one of 64 by 32 of which only the left half has the stencil that the draw asks for
// - one of 64 by 32 of which only the left half is inside the region clip
// - with SET one that is visible, one that is hidden, and one whose program discards all of it
// Scene 2 draws three of them again, after the counter of the first core got 0x100 for the hidden ones
// and nothing else was cleared: what a scene does with the value that is already in memory.
// Scenes 3 and 4 draw one of 64 by 64 with 4 and with 2 samples a pixel.
// Scenes 5 to 7 have two sided drawing, with a counter for each side: one of 32 by 32 and one of 64 by 32
// with its corners in the other direction. The first scene has the test on for both sides, the others for
// one of them. The GPU counts both sides in the counter of the back.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 128
#define COLOR_BYTES (SIZE * SIZE * 4)
#define CORES 4
#define COUNTERS 16

enum {
    ONE,
    TWO,
    HALF_HIDDEN,
    HIDDEN,
    PAST_EDGE,
    DRAWN_TWICE,
    DISABLED,
    STENCIL,
    REGION_CLIP,
    SET,
    SET_HIDDEN,
    SET_DISCARDED,
    COUNTER_COUNT
};

static const char *const names[COUNTER_COUNT] = {
    "one rectangle", "two rectangles", "half hidden", "hidden", "past the edge", "drawn twice", "disabled",
    "stencil", "region clip", "set", "set, hidden", "set, discarded",
};

static volatile unsigned int *counters;
static SceGxmColorSurface surface;
static SceGxmDepthStencilSurface depth_surface;
static SceGxmFragmentProgram *program;
static SceGxmFragmentProgram *discard_program;

static void clear_counters(void) {
    for (int i = 0; i < CORES * COUNTERS; i++)
        counters[i] = 0;
}

// The sum of a counter over all cores
static unsigned int count_of(int counter) {
    unsigned int sum = 0;
    for (int core = 0; core < CORES; core++)
        sum += counters[core * COUNTERS + counter];
    return sum;
}

// The draws that follow count in counter
static void count_in(int counter, SceGxmVisibilityTestOp op) {
    sceGxmSetFrontVisibilityTestIndex(render_context, counter);
    sceGxmSetFrontVisibilityTestOp(render_context, op);
    sceGxmSetFrontVisibilityTestEnable(render_context, SCE_GXM_VISIBILITY_TEST_ENABLED);
}

static void stop_counting(void) {
    sceGxmSetFrontVisibilityTestEnable(render_context, SCE_GXM_VISIBILITY_TEST_DISABLED);
}

static void set_depth(SceGxmDepthFunc func, SceGxmDepthWriteMode write) {
    sceGxmSetFrontDepthFunc(render_context, func);
    sceGxmSetBackDepthFunc(render_context, func);
    sceGxmSetFrontDepthWriteEnable(render_context, write);
    sceGxmSetBackDepthWriteEnable(render_context, write);
}

static void set_stencil(SceGxmStencilFunc func, SceGxmStencilOp pass, unsigned int ref) {
    sceGxmSetFrontStencilFunc(render_context, func, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, pass, 0xFF, 0xFF);
    sceGxmSetFrontStencilRef(render_context, ref);
}

static void rect(float x, float y, float width, float height) {
    render_rect(program, x, y, x + width, y + height, 0.5f, 0xFF00FF00u);
}

// The left 32 by 64 pixels get depth 0.25, and what is drawn after it has to be in front of what is there
static void draw_near_rect(void) {
    set_depth(SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_WRITE_ENABLED);
    render_rect(program, 0, 0, 32, 64, 0.25f, 0xFF0000FFu);
    set_depth(SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_DEPTH_WRITE_DISABLED);
}

static void scene_1(SceGxmRenderTarget *target) {
    clear_counters();
    render_begin_surface(target, NULL, &surface, &depth_surface, SIZE, SIZE);
    draw_near_rect();

    count_in(ONE, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    rect(64, 0, 64, 64);
    count_in(TWO, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    rect(64, 64, 32, 32);
    rect(96, 96, 32, 32);
    count_in(HALF_HIDDEN, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    rect(0, 0, 64, 64);
    count_in(HIDDEN, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    rect(0, 0, 32, 32);
    count_in(PAST_EDGE, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    rect(96, 64, 64, 64);
    count_in(DRAWN_TWICE, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    rect(0, 64, 32, 32);
    rect(0, 64, 32, 32);
    count_in(DISABLED, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    stop_counting();
    rect(64, 0, 64, 64);

    set_stencil(SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE, 1);
    rect(64, 0, 32, 32);
    set_stencil(SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP, 1);
    count_in(STENCIL, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    rect(64, 0, 64, 32);
    set_stencil(SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP, 0);

    count_in(REGION_CLIP, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 96, 31, 127);
    rect(0, 96, 64, 32);
    sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, SIZE - 1, SIZE - 1);

    count_in(SET, SCE_GXM_VISIBILITY_TEST_OP_SET);
    rect(72, 8, 16, 16);
    count_in(SET_HIDDEN, SCE_GXM_VISIBILITY_TEST_OP_SET);
    rect(8, 8, 16, 16);
    count_in(SET_DISCARDED, SCE_GXM_VISIBILITY_TEST_OP_SET);
    render_rect(discard_program, 72, 40, 88, 56, 0.5f, 0xFF00FF00u);
    stop_counting();
    PRINTF(render_end_surface(), "scene 1");
    for (int i = 0; i < COUNTER_COUNT; i++)
        PRINTF(count_of(i), "scene 1: %s", names[i]);
}

static void scene_2(SceGxmRenderTarget *target) {
    counters[HIDDEN] = 0x100;
    counters[SET_HIDDEN] = 0x100;
    render_begin_surface(target, NULL, &surface, &depth_surface, SIZE, SIZE);
    draw_near_rect();
    count_in(ONE, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    rect(64, 0, 64, 64);
    count_in(HIDDEN, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    rect(0, 0, 32, 32);
    count_in(SET_HIDDEN, SCE_GXM_VISIBILITY_TEST_OP_SET);
    rect(8, 8, 16, 16);
    stop_counting();
    PRINTF(render_end_surface(), "scene 2");
    static const int drawn[] = { ONE, HIDDEN, SET_HIDDEN, TWO };
    for (unsigned int i = 0; i < sizeof(drawn) / sizeof(drawn[0]); i++)
        PRINTF(count_of(drawn[i]), "scene 2: %s%s", names[drawn[i]], drawn[i] == TWO ? ", which it doesn't draw" : "");
}

// One rectangle with several samples a pixel, on a surface that gets the average of them
static void multisampled_scene(const char *name, SceGxmMultisampleMode mode, void *color) {
    SceGxmColorSurface averaged;
    int error = sceGxmColorSurfaceInit(&averaged, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                       SIZE, SIZE, SIZE, color);
    SceGxmRenderTarget *target = NULL;
    if (error >= 0)
        error = render_create_target_multisample(SIZE, SIZE, mode, &target);
    SceGxmFragmentProgram *multisampled = NULL;
    if (error >= 0)
        multisampled = render_color_program_multisample(NULL, mode, &error);
    PRINTF(error, "%s: set up", name);
    if (error < 0)
        return;

    clear_counters();
    render_begin_surface(target, NULL, &averaged, NULL, SIZE, SIZE);
    count_in(ONE, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    render_rect(multisampled, 32, 32, 96, 96, 0.5f, 0xFF00FF00u);
    stop_counting();
    PRINTF(render_end_surface(), "%s", name);
    PRINTF(count_of(ONE), "%s: %s", name, names[ONE]);
    sceGxmDestroyRenderTarget(target);
}

static void two_sided_scene(const char *name, SceGxmRenderTarget *target, SceGxmVisibilityTestMode front,
                            SceGxmVisibilityTestMode back) {
    clear_counters();
    render_begin_surface(target, NULL, &surface, &depth_surface, SIZE, SIZE);
    sceGxmSetTwoSidedEnable(render_context, SCE_GXM_TWO_SIDED_ENABLED);
    count_in(0, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    sceGxmSetFrontVisibilityTestEnable(render_context, front);
    sceGxmSetBackVisibilityTestIndex(render_context, 1);
    sceGxmSetBackVisibilityTestOp(render_context, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    sceGxmSetBackVisibilityTestEnable(render_context, back);
    rect(0, 0, 32, 32);
    // From the right edge to the left one
    rect(128, 64, -64, 32);
    stop_counting();
    sceGxmSetBackVisibilityTestEnable(render_context, SCE_GXM_VISIBILITY_TEST_DISABLED);
    sceGxmSetTwoSidedEnable(render_context, SCE_GXM_TWO_SIDED_DISABLED);
    PRINTF(render_end_surface(), "%s", name);
    PRINTF(count_of(0), "%s: counter of the front", name);
    PRINTF(count_of(1), "%s: counter of the back", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    void *color = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, COLOR_BYTES, &error);
    PRINT("make the color memory", error);
    void *depth = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, COLOR_BYTES, &error);
    PRINT("make the depth memory", error);
    counters = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, CORES * COUNTERS * 4, &error);
    PRINT("make the memory of the counters", error);
    if (color == NULL || depth == NULL || counters == NULL)
        test_exit();

    PRINT("make the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE,
                                 color));
    PRINT("make the depth surface",
          sceGxmDepthStencilSurfaceInit(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                        SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, SIZE, depth, NULL));
    SceGxmRenderTarget *target = NULL;
    PRINT("make the render target", render_create_target(SIZE, SIZE, &target));
    program = render_color_program(NULL);
    discard_program = render_discard_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("make the programs", program == NULL ? -1 : error);
    if (target == NULL || program == NULL || discard_program == NULL)
        test_exit();
    PRINT("set the counters", sceGxmSetVisibilityBuffer(render_context, (void *)counters, COUNTERS * 4));

    scene_1(target);
    scene_2(target);
    multisampled_scene("4 samples", SCE_GXM_MULTISAMPLE_4X, color);
    multisampled_scene("2 samples", SCE_GXM_MULTISAMPLE_2X, color);
    two_sided_scene("two sided", target, SCE_GXM_VISIBILITY_TEST_ENABLED, SCE_GXM_VISIBILITY_TEST_ENABLED);
    two_sided_scene("two sided, only the front", target, SCE_GXM_VISIBILITY_TEST_ENABLED,
                    SCE_GXM_VISIBILITY_TEST_DISABLED);
    two_sided_scene("two sided, only the back", target, SCE_GXM_VISIBILITY_TEST_DISABLED,
                    SCE_GXM_VISIBILITY_TEST_ENABLED);

    test_exit();
    return 0;
}
