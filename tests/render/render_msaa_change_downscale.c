// Checks that a scene with 4x multisampling can load the depth of one that differs in the downscale of its color
// surface. The depth has a value for each sample with and without downscale, so it is the same surface for both.
// The render target has 64 by 64 pixels. The surfaces are linear, in USER_RW_UNCACHE memory that is new for each case.
// A color surface is A8B8G8R8 and has 64 by 64 pixels with downscale and 128 by 128 without. The depth surface is DF32
// and has 128 by 128 samples. All edges are between pixels of the target, so all samples of a pixel are the same.
// The first scene stores the depth. It draws 16 blocks of 16 by 16 pixels, at depth 1 / 4 if the block is even and at
// 3 / 4 if it is odd. The second scene has a color surface of its own and loads the depth. It draws black over
// everything without a test, then white at depth 1 / 2 with the depth test less, so the odd blocks get white. Nothing
// reads the memory between them. Then the CPU counts the right pixels of each color.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define TARGET 64
#define SAMPLES (2 * TARGET)
#define MAX_PIXELS (SAMPLES * SAMPLES)
#define BLOCK 16
#define BLOCKS (TARGET / BLOCK)
#define BLACK 0xFF000000u
#define WHITE 0xFFFFFFFFu
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
// The depth and the color of both scenes
#define CASE_SURFACES 3

static const struct {
    const char *name;
    // Whether each scene downscales
    int downscale[2];
} cases[] = {
    { "with downscale, then without", { 1, 0 } },
    { "without downscale, then with", { 0, 1 } },
};

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

static int run_scene(int second, int downscale, volatile unsigned int *depth_memory,
                     volatile unsigned int *color_memory) {
    const int size = downscale ? TARGET : SAMPLES;
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmColorSurfaceInit(
        &color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
        downscale ? SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE : SCE_GXM_COLOR_SURFACE_SCALE_NONE,
        SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, size, size, size, (void *)color_memory);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SAMPLES, (void *)depth_memory,
                                              NULL);
    if (error < 0)
        return error;
    if (second)
        sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    else
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = render_begin_surface(target, NULL, &color, &depth, TARGET, TARGET);
    if (error < 0) {
        // This clears the error for the next scene
        render_end_surface();
        return error;
    }
    if (second) {
        render_rect(program, 0, 0, TARGET, TARGET, 0.5f, BLACK);
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_LESS);
        render_rect(program, 0, 0, TARGET, TARGET, 0.5f, WHITE);
    } else {
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        for (int y = 0; y < BLOCKS; y++)
            for (int x = 0; x < BLOCKS; x++)
                render_rect(program, x * BLOCK, y * BLOCK, (x + 1) * BLOCK, (y + 1) * BLOCK,
                            (y * BLOCKS + x) % 2 == 0 ? 0.25f : 0.75f, WHITE);
    }
    return render_end_surface();
}

static void run_case(int index, volatile unsigned int *memory) {
    volatile unsigned int *color = memory + 2 * MAX_PIXELS;
    int error = run_scene(0, cases[index].downscale[0], memory, memory + MAX_PIXELS);
    if (error == 0)
        error = run_scene(1, cases[index].downscale[1], memory, color);
    PRINTF(error, "%s: scenes", cases[index].name);
    if (error < 0)
        return;
    const int size = cases[index].downscale[1] ? TARGET : SAMPLES, block = size / BLOCKS;
    int black = 0, white = 0;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            if ((y / block * BLOCKS + x / block) % 2 == 0)
                black += color[y * size + x] == BLACK;
            else
                white += color[y * size + x] == WHITE;
        }
    }
    PRINTF(black, "%s: black pixels in the near blocks", cases[index].name);
    PRINTF(white, "%s: white pixels in the far blocks", cases[index].name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target_multisample(TARGET, TARGET, SCE_GXM_MULTISAMPLE_4X, &target);
    PRINT("create the render target", error);
    if (error < 0)
        test_exit();
    program = render_color_program_multisample(NULL, SCE_GXM_MULTISAMPLE_4X, &error);
    PRINT("create the program", error);
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          COUNT(cases) * CASE_SURFACES * MAX_PIXELS * 4, &error);
    PRINT("allocate the memory", error);
    if (program == NULL || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(cases); i++)
        run_case(i, memory + i * CASE_SURFACES * MAX_PIXELS);
    test_exit();
    return 0;
}
