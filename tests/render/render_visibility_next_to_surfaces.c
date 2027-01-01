// Checks that a scene stores its surfaces and counts its visible samples when all of them share a page of memory.
//
// One block of USER_RW_UNCACHE memory has a linear DF32 depth surface, the visibility buffer with 16 counters for each
// of the four GPU cores, and a linear A8B8G8R8 color surface. Both surfaces have 64 by 64 pixels. The depth surface
// starts 0x100 bytes after the start of a page, so the other two start in the page that it ends in. The CPU sets the
// counters to 0, and doesn't use the surfaces until the last scene has ended.
//
// Each of four scenes draws one rectangle over all of both surfaces, with force store on, in a color and a depth of its
// own. Its visibility test adds the samples to counter 3. Each scene is waited for, and the CPU reads the counters
// after it, like games do. After the last scene the test counts the pixels with its color and the samples with its
// depth.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define PIXELS (SIZE * SIZE)
#define CORES 4
#define COUNTERS 16
#define COUNTER 3
#define SCENES 4
// In words
#define DEPTH_START 0x40
#define COUNTERS_START (DEPTH_START + PIXELS)
#define COLOR_START (COUNTERS_START + CORES * COUNTERS)
#define BLOCK_WORDS (COLOR_START + PIXELS)

static const unsigned int colors[SCENES] = { 0xFF0000FFu, 0xFF00FF00u, 0xFFFF0000u, 0xFF2040C0u };
static const float depths[SCENES] = { 0.75f, 0.25f, 0.5f, 0.125f };

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned int *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_WORDS * 4, &error);
    PRINT("allocate the memory", error);
    SceGxmRenderTarget *target;
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    SceGxmFragmentProgram *program = render_color_program(NULL);
    PRINT("create the program", program == NULL ? -1 : 0);
    if (memory == NULL || created != 0 || program == NULL)
        test_exit();

    volatile float *depth_samples = (volatile float *)(memory + DEPTH_START);
    volatile unsigned int *counters = memory + COUNTERS_START, *pixels = memory + COLOR_START;
    for (int i = 0; i < CORES * COUNTERS; i++)
        counters[i] = 0;

    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                   SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                   SIZE, (void *)pixels);
    PRINT("make the color surface", error);
    if (error == 0) {
        error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, (void *)depth_samples, NULL);
        PRINT("make the depth surface", error);
    }
    if (error == 0) {
        error = sceGxmSetVisibilityBuffer(render_context, (void *)counters, COUNTERS * 4);
        PRINT("set the visibility buffer", error);
    }
    if (error != 0)
        test_exit();
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);

    for (int scene = 0; scene < SCENES; scene++) {
        error = render_begin_surface(target, NULL, &color, &depth, SIZE, SIZE);
        if (error == 0) {
            sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
            sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
            sceGxmSetFrontVisibilityTestIndex(render_context, COUNTER);
            sceGxmSetFrontVisibilityTestOp(render_context, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
            sceGxmSetFrontVisibilityTestEnable(render_context, SCE_GXM_VISIBILITY_TEST_ENABLED);
            render_rect(program, 0, 0, SIZE, SIZE, depths[scene], colors[scene]);
            sceGxmSetFrontVisibilityTestEnable(render_context, SCE_GXM_VISIBILITY_TEST_DISABLED);
            error = render_end_surface();
        }
        PRINTF(error, "scene %d", scene + 1);
        if (error != 0)
            test_exit();
        unsigned int counted = 0, others = 0;
        for (int i = 0; i < CORES * COUNTERS; i++) {
            if (i % COUNTERS == COUNTER)
                counted += counters[i];
            else
                others += counters[i] != 0;
        }
        PRINTF(counted, "scene %d: samples counted so far", scene + 1);
        PRINTF(others, "scene %d: other counters that aren't 0", scene + 1);
    }

    int right_colors = 0, right_depths = 0;
    for (int i = 0; i < PIXELS; i++) {
        right_colors += pixels[i] == colors[SCENES - 1];
        right_depths += depth_samples[i] == depths[SCENES - 1];
    }
    PRINT("pixels with the color of the last scene", right_colors);
    PRINT("samples with the depth of the last scene", right_depths);
    test_exit();
    return 0;
}
