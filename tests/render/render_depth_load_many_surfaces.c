// Checks that a scene loads the right depth and stencil when many other surfaces were drawn since they were stored.
// There are 96 linear DF32_S8 surfaces of 32 by 32 samples with a stride of 32, in USER_RW_UNCACHE memory that nothing
// used before. A scene with force store on draws a depth and a stencil value of its own to each. Then a scene for each
// surface, in the same order, has force load on and force store off. It draws white over all of an A8B8G8R8 output of
// its own, with the depth and the stencil test EQUAL to the values of the surface, and writes neither of them. In a
// second pass the first 8 surfaces get new values, and all 96 are loaded again for other outputs.
// Every scene is waited for, and the CPU reads only the outputs, at the end of each pass. The test prints how many
// pixels of all outputs are white, and how many outputs are all white.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SURFACES 96
// The first surfaces that the second pass draws again
#define REDRAWN 8
#define SIZE 32
#define PIXELS (SIZE * SIZE)
#define PASSES 2
#define WHITE 0xFFFFFFFF
// The depth and then the stencil of a surface
#define DEPTH_WORDS PIXELS
#define STENCIL_WORDS (PIXELS / 4)
#define SURFACE_WORDS (DEPTH_WORDS + STENCIL_WORDS)

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

// The stencil value of a surface, and its depth in steps of 1 / 256. The redrawn ones get another in the second pass.
static unsigned int surface_value(int pass, int surface) {
    return surface + 1 + (pass > 0 && surface < REDRAWN ? SURFACES : 0);
}

// Stores value as the depth and stencil of the surface at memory, or loads them and draws white where they are value
static int run_scene(volatile unsigned int *memory, volatile unsigned int *output, unsigned int value, int loads) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface surface;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                       SIZE, SIZE, (void *)output);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&surface, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, (void *)memory,
                                              (void *)(memory + DEPTH_WORDS));
    if (error < 0)
        return error;
    if (loads)
        sceGxmDepthStencilSurfaceSetForceLoadMode(&surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    else
        sceGxmDepthStencilSurfaceSetForceStoreMode(&surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = render_begin_surface(target, NULL, &color, &surface, SIZE, SIZE);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context,
                                   loads ? SCE_GXM_DEPTH_WRITE_DISABLED : SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, loads ? SCE_GXM_DEPTH_FUNC_EQUAL : SCE_GXM_DEPTH_FUNC_ALWAYS);
    const SceGxmStencilOp op = loads ? SCE_GXM_STENCIL_OP_KEEP : SCE_GXM_STENCIL_OP_REPLACE;
    sceGxmSetFrontStencilRef(render_context, value);
    sceGxmSetFrontStencilFunc(render_context, loads ? SCE_GXM_STENCIL_FUNC_EQUAL : SCE_GXM_STENCIL_FUNC_ALWAYS, op, op,
                              op, 0xFF, 0xFF);
    render_rect(program, 0, 0, SIZE, SIZE, value / 256.0f, loads ? WHITE : 0xFF000000);
    return render_end_surface();
}

static void run_pass(int pass, volatile unsigned int *surfaces, volatile unsigned int *outputs) {
    // The color of the scenes that store doesn't matter, so they all share one more surface
    volatile unsigned int *unused = outputs + SURFACES * PIXELS;
    const int drawn = pass > 0 ? REDRAWN : SURFACES;
    int error = 0;
    for (int i = 0; i < drawn && error == 0; i++)
        error = run_scene(surfaces + i * SURFACE_WORDS, unused, surface_value(pass, i), 0);
    for (int i = 0; i < SURFACES * PIXELS; i++)
        outputs[i] = 0;
    for (int i = 0; i < SURFACES && error == 0; i++)
        error = run_scene(surfaces + i * SURFACE_WORDS, outputs + i * PIXELS, surface_value(pass, i), 1);
    PRINTF(error, "pass %d: scenes", pass);
    int white = 0, all_white = 0;
    for (int i = 0; i < SURFACES; i++) {
        int count = 0;
        for (int j = 0; j < PIXELS; j++)
            count += outputs[i * PIXELS + j] == WHITE;
        white += count;
        all_white += count == PIXELS;
    }
    PRINTF(white, "pass %d: white pixels", pass);
    PRINTF(all_white, "pass %d: outputs all white", pass);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    program = render_color_program(NULL);
    PRINT("create the program", program == NULL ? -1 : 0);
    int error = 0;
    const unsigned int output_words = (SURFACES + 1) * PIXELS;
    volatile unsigned int *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                (SURFACES * SURFACE_WORDS + PASSES * output_words) * 4, &error);
    PRINT("allocate the memory", error);
    if (created < 0 || program == NULL || memory == NULL)
        test_exit();

    for (int pass = 0; pass < PASSES; pass++)
        run_pass(pass, memory, memory + SURFACES * SURFACE_WORDS + pass * output_words);
    test_exit();
    return 0;
}
