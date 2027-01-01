// Checks that the GPU sees what visibility tests count in memory that it drew to before.
//
// Each case uses new USER_RW_UNCACHE memory. The CPU writes gray to a linear A8B8G8R8 surface of 64 by 64 pixels, and a
// scene draws 0 over all of it. The visibility buffer starts at the same address and has 64 counters for each of the
// four GPU cores, so each core counts in its own row of pixels. A scene on another surface draws a rectangle of 32 by
// 32 pixels, 0x400 samples, and counts them in counter 5. Each scene is waited for, and the CPU doesn't use the memory
// until the last one has ended. The cases differ in the last scene:
// - "sampled": draws the surface with the counters as a texture, 1:1 with point filtering, over an output that starts
//   with gray. The test looks at the output.
// - "drawn to again": draws green to rows 32 to 63 of the surface with the counters. The test looks at that surface.
// The test prints the sum of the counters of all cores, how many pixels are green, and how many of the others aren't 0.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define PIXELS (SIZE * SIZE)
// The surface with the counters, the color surface of the scene that counts, and the output
#define CASE_SURFACES 3
#define CORES 4
#define COUNTERS SIZE
#define COUNTER 5
#define GREEN 0xFF00FF00u
#define GRAY 0xFF808080u

enum { SAMPLED, DRAWN_TO_AGAIN, CASE_COUNT };
static const char *const names[CASE_COUNT] = { "sampled", "drawn to again" };

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_program, *texture_program;

// Starts a scene on a linear A8B8G8R8 surface at pixels
static int begin_scene(volatile unsigned int *pixels) {
    SceGxmColorSurface surface;
    const int error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                             SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                             SIZE, SIZE, SIZE, (void *)pixels);
    return error < 0 ? error : render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
}

// Draws color to the rows from first_row on, and waits for the GPU
static int color_scene(volatile unsigned int *pixels, int first_row, unsigned int color) {
    const int error = begin_scene(pixels);
    if (error < 0)
        return error;
    render_rect(color_program, 0, first_row, SIZE, SIZE, 0.5f, color);
    return render_end_surface();
}

// Counts the samples of a rectangle that it draws to the surface at pixels, and waits for the GPU
static int counting_scene(volatile unsigned int *pixels, volatile unsigned int *counters) {
    int error = sceGxmSetVisibilityBuffer(render_context, (void *)counters, COUNTERS * 4);
    if (error == 0)
        error = begin_scene(pixels);
    if (error < 0)
        return error;
    sceGxmSetFrontVisibilityTestIndex(render_context, COUNTER);
    sceGxmSetFrontVisibilityTestOp(render_context, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    sceGxmSetFrontVisibilityTestEnable(render_context, SCE_GXM_VISIBILITY_TEST_ENABLED);
    render_rect(color_program, 0, 0, SIZE / 2, SIZE / 2, 0.5f, GREEN);
    sceGxmSetFrontVisibilityTestEnable(render_context, SCE_GXM_VISIBILITY_TEST_DISABLED);
    return render_end_surface();
}

static int sampling_scene(volatile unsigned int *pixels, volatile unsigned int *output) {
    SceGxmTexture texture;
    int error = sceGxmTextureInitLinear(&texture, (const void *)pixels, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, SIZE, SIZE, 0);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = begin_scene(output);
    if (error < 0)
        return error;
    render_textured_rect(texture_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
    return render_end_surface();
}

static void run_case(int index, volatile unsigned int *counters) {
    const char *name = names[index];
    volatile unsigned int *color = counters + PIXELS, *output = color + PIXELS;
    for (int i = 0; i < PIXELS; i++)
        counters[i] = output[i] = GRAY;

    int error = color_scene(counters, 0, 0);
    if (error == 0)
        error = counting_scene(color, counters);
    if (error == 0)
        error = index == SAMPLED ? sampling_scene(counters, output) : color_scene(counters, SIZE / 2, GREEN);
    PRINTF(error, "%s: scenes", name);
    if (error < 0)
        return;

    const volatile unsigned int *pixels = index == SAMPLED ? output : counters;
    unsigned int counted = 0;
    int green = 0, others = 0;
    for (int i = 0; i < PIXELS; i++) {
        const unsigned int value = pixels[i];
        if (i < CORES * COUNTERS && i % COUNTERS == COUNTER)
            counted += value;
        else if (value == GREEN)
            green++;
        else if (value != 0)
            others++;
    }
    PRINTF(counted, "%s: counted samples", name);
    PRINTF(green, "%s: green pixels", name);
    PRINTF(others, "%s: other pixels that aren't 0", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          CASE_COUNT * CASE_SURFACES * PIXELS * 4, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    color_program = render_color_program(NULL);
    texture_program = render_texture_program(NULL);
    PRINT("create the programs", color_program == NULL || texture_program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || color_program == NULL || texture_program == NULL)
        test_exit();

    for (int i = 0; i < CASE_COUNT; i++)
        run_case(i, memory + i * CASE_SURFACES * PIXELS);
    test_exit();
    return 0;
}
