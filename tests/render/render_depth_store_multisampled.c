// Checks the depth and stencil that multisampled scenes store to memory and load from it.
// The render targets have 64 by 64 pixels. The depth has a value for each sample, so 64 by 128 with 2x multisampling
// and 128 by 128 with 4x, and the stencil too. The surfaces are linear and DF32_S8 with a stride of 128, in
// USER_RW_UNCACHE memory that is new for each use. The A8B8G8R8 color surface has a pixel for each pixel of the target,
// or one for each sample in the case without downscale.
// The target has 16 blocks of 16 by 16 pixels. All edges are between pixels, so all samples of a pixel are the same.
// Block b has depth (b + 1) / 32 and stencil b + 1. For each case:
// - "stored": a scene with force store on and force load off draws the blocks. The CPU counts the samples with the
//   right depth, at most 1 away in the last bit, and the right stencil.
// - "loaded": the CPU writes the blocks to other memory. A scene with force load on draws white over each block at its
//   depth, where the depth and the stencil are equal. The CPU counts the white pixels.
// - "one sample": the same in other memory, but the last sample of each pixel is different. Its depth is 0 if b is
//   even, and its stencil is 0 if b is odd. The color starts as 0, so pixels are partly white with downscale. Without
//   it the CPU also counts the different samples that are still 0.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define TARGET 64
#define STRIDE (2 * TARGET)
#define SAMPLES (STRIDE * STRIDE)
#define BLOCK 16
#define BLOCKS (TARGET / BLOCK)
#define WHITE 0xFFFFFFFFu
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
// The color, the depth and the stencil of one use, with 4 bytes for each sample
#define USE_BYTES (3 * SAMPLES * 4)
#define USES 3

typedef union depth_bits {
    unsigned int word;
    float depth;
} depth_bits;

typedef struct surfaces {
    volatile unsigned int *color, *depth;
    volatile unsigned char *stencil;
} surfaces;

static const struct {
    const char *name;
    SceGxmMultisampleMode mode;
    SceGxmColorSurfaceScaleMode scale;
    int samples_x, samples_y;
} cases[] = {
    { "2x", SCE_GXM_MULTISAMPLE_2X, SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE, 1, 2 },
    { "4x", SCE_GXM_MULTISAMPLE_4X, SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE, 2, 2 },
    { "4x without downscale", SCE_GXM_MULTISAMPLE_4X, SCE_GXM_COLOR_SURFACE_SCALE_NONE, 2, 2 },
};

static SceGxmRenderTarget *targets[COUNT(cases)];
static SceGxmFragmentProgram *programs[COUNT(cases)];

static depth_bits block_depth(int block) {
    return (depth_bits){ .depth = (block + 1) / 32.0f };
}

static surfaces get_surfaces(volatile unsigned int *memory) {
    return (surfaces){ memory, memory + SAMPLES, (volatile unsigned char *)(memory + 2 * SAMPLES) };
}

static int block_of_sample(int index, int x, int y) {
    return y / (BLOCK * cases[index].samples_y) * BLOCKS + x / (BLOCK * cases[index].samples_x);
}

static int run_scene(int index, int load, const surfaces *memory) {
    const int downscale = cases[index].scale == SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE;
    const int size = downscale ? TARGET : 2 * TARGET;
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       cases[index].scale, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, size, size, STRIDE,
                                       (void *)memory->color);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, STRIDE, (void *)memory->depth,
                                              (void *)memory->stencil);
    if (error < 0)
        return error;
    if (load)
        sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    else
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = render_begin_surface(targets[index], NULL, &color, &depth, TARGET, TARGET);
    if (error < 0) {
        // This clears the error for the next scene
        render_end_surface();
        return error;
    }
    sceGxmSetFrontDepthFunc(render_context, load ? SCE_GXM_DEPTH_FUNC_EQUAL : SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(render_context, load ? SCE_GXM_DEPTH_WRITE_DISABLED : SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontStencilFunc(render_context, load ? SCE_GXM_STENCIL_FUNC_EQUAL : SCE_GXM_STENCIL_FUNC_ALWAYS,
                              SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                              load ? SCE_GXM_STENCIL_OP_KEEP : SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    for (int block = 0; block < BLOCKS * BLOCKS; block++) {
        const int x = block % BLOCKS * BLOCK, y = block / BLOCKS * BLOCK;
        sceGxmSetFrontStencilRef(render_context, block + 1);
        render_rect(programs[index], x, y, x + BLOCK, y + BLOCK, block_depth(block).depth, WHITE);
    }
    return render_end_surface();
}

static void check_store(int index, const surfaces *memory) {
    const int error = run_scene(index, 0, memory);
    PRINTF(error, "%s, stored: scene", cases[index].name);
    if (error < 0)
        return;
    int depths = 0, stencils = 0;
    for (int y = 0; y < TARGET * cases[index].samples_y; y++) {
        for (int x = 0; x < TARGET * cases[index].samples_x; x++) {
            const int block = block_of_sample(index, x, y);
            const unsigned int right = block_depth(block).word, stored = memory->depth[y * STRIDE + x];
            depths += stored >= right - 1 && stored <= right + 1;
            stencils += memory->stencil[y * STRIDE + x] == block + 1;
        }
    }
    PRINTF(depths, "%s, stored: right depths", cases[index].name);
    PRINTF(stencils, "%s, stored: right stencils", cases[index].name);
}

static void check_load(int index, int one_sample, const surfaces *memory) {
    const char *use = one_sample ? "one sample" : "loaded";
    const int samples_x = cases[index].samples_x, samples_y = cases[index].samples_y;
    for (int y = 0; y < TARGET * samples_y; y++) {
        for (int x = 0; x < TARGET * samples_x; x++) {
            const int block = block_of_sample(index, x, y);
            const int different = one_sample && x % samples_x == samples_x - 1 && y % samples_y == samples_y - 1;
            memory->depth[y * STRIDE + x] = different && block % 2 == 0 ? 0 : block_depth(block).word;
            memory->stencil[y * STRIDE + x] = different && block % 2 != 0 ? 0 : block + 1;
        }
    }
    const int size = cases[index].scale == SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE ? TARGET : 2 * TARGET;
    for (int i = 0; i < SAMPLES; i++)
        memory->color[i] = 0;
    const int error = run_scene(index, 1, memory);
    PRINTF(error, "%s, %s: scene", cases[index].name, use);
    if (error < 0)
        return;
    int white = 0, partly = 0, untouched = 0;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            const unsigned int pixel = memory->color[y * STRIDE + x];
            white += pixel == WHITE;
            partly += pixel != WHITE && pixel != 0;
            untouched += pixel == 0 && x % 2 == 1 && y % 2 == 1;
        }
    }
    PRINTF(white, "%s, %s: white pixels", cases[index].name, use);
    if (one_sample)
        PRINTF(partly, "%s, %s: partly white pixels", cases[index].name, use);
    if (one_sample && size > TARGET)
        PRINTF(untouched, "%s, %s: different samples that are still 0", cases[index].name, use);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    for (int i = 0; i < (int)COUNT(cases) && error == 0; i++) {
        error = render_create_target_multisample(TARGET, TARGET, cases[i].mode, &targets[i]);
        if (error == 0)
            programs[i] = render_color_program_multisample(NULL, cases[i].mode, &error);
    }
    PRINT("create the render targets and programs", error);
    if (error < 0)
        test_exit();
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          USES * COUNT(cases) * USE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (memory == NULL)
        test_exit();

    for (int i = 0; i < (int)COUNT(cases); i++) {
        surfaces uses[USES];
        for (int use = 0; use < USES; use++)
            uses[use] = get_surfaces(memory + (USES * i + use) * (USE_BYTES / 4));
        check_store(i, &uses[0]);
        check_load(i, 0, &uses[1]);
        check_load(i, 1, &uses[2]);
    }
    test_exit();
    return 0;
}
