// Checks scenes with 4x multisampling whose color surface has a pixel for each sample.
// The render target has 64 by 64 pixels, so the surfaces have 128 by 128, linear, in USER_RW_UNCACHE memory that is new
// for each case. All edges are between pixels of the target, so all samples of a pixel are the same.
// The first scene draws 16 blocks of 16 by 16 pixels, or 32 by 32 samples, in a color of their own. Block b is at depth
// 1 / 4 if b is even and 3 / 4 if it is odd. The cases are:
// - "no depth surface": the scene has no depth stencil surface, so it draws only the blocks
// - "depth surface": it has a DF32 surface with force store on. After the blocks it draws white over everything at
//   depth 1 / 2 with the depth test less, so the odd blocks get white
// The CPU counts the pixels with the right color. With a depth surface, a second scene without multisampling draws the
// depth as an F32 texture of 128 by 128 before that, 1:1 with point filtering, over an A8B8G8R8 output. The lowest byte
// of a depth is the red the shader gets, so the depths are the ones closest to the values above that end in 0x40 and
// 0xC0. The CPU counts the pixels with the right red, at most 1 away.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define TARGET 64
#define SIZE (2 * TARGET)
#define PIXELS (SIZE * SIZE)
#define BLOCK 16
#define BLOCKS (TARGET / BLOCK)
#define WHITE 0xFFFFFFFFu
#define CASES 2
// The color, the depth and the output
#define CASE_SURFACES 3

typedef union depth_bits {
    unsigned int word;
    float depth;
} depth_bits;

static const depth_bits near_depth = { 0x3E800040 }, far_depth = { 0x3F4000C0 };

static SceGxmRenderTarget *target, *output_target;
static SceGxmFragmentProgram *program, *red_program;

static unsigned int block_color(int block) {
    return 0xFF000000 | (block * 15 + 10) << 16 | (250 - block * 15) << 8 | (block * 7 + 3);
}

static int init_color(SceGxmColorSurface *color, volatile unsigned int *memory) {
    return sceGxmColorSurfaceInit(color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                  SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                  SIZE, (void *)memory);
}

static int draw_blocks(volatile unsigned int *color_memory, volatile unsigned int *depth_memory) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = init_color(&color, color_memory);
    if (error == 0 && depth_memory != NULL) {
        error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, (void *)depth_memory, NULL);
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    }
    if (error < 0)
        return error;
    error = render_begin_surface(target, NULL, &color, depth_memory != NULL ? &depth : NULL, TARGET, TARGET);
    if (error < 0) {
        // This clears the error for the next scene
        render_end_surface();
        return error;
    }
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    for (int block = 0; block < BLOCKS * BLOCKS; block++) {
        const int x = block % BLOCKS * BLOCK, y = block / BLOCKS * BLOCK;
        render_rect(program, x, y, x + BLOCK, y + BLOCK, block % 2 == 0 ? near_depth.depth : far_depth.depth,
                    block_color(block));
    }
    if (depth_memory != NULL) {
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_LESS);
        render_rect(program, 0, 0, TARGET, TARGET, 0.5f, WHITE);
    }
    return render_end_surface();
}

static int draw_depth(volatile unsigned int *depth_memory, volatile unsigned int *output_memory) {
    SceGxmTexture texture;
    SceGxmColorSurface output;
    int error = sceGxmTextureInitLinear(&texture, (const void *)depth_memory, SCE_GXM_TEXTURE_FORMAT_F32_R, SIZE, SIZE,
                                        0);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = init_color(&output, output_memory);
    if (error < 0)
        return error;
    error = render_begin_surface(output_target, NULL, &output, NULL, SIZE, SIZE);
    if (error < 0) {
        // This clears the error for the next scene
        render_end_surface();
        return error;
    }
    render_textured_rect(red_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
    return render_end_surface();
}

static void run_case(int with_depth, volatile unsigned int *memory) {
    const char *name = with_depth ? "depth surface" : "no depth surface";
    volatile unsigned int *depth = memory + PIXELS, *output = depth + PIXELS;
    for (int i = 0; i < PIXELS; i++)
        output[i] = 0;
    int error = draw_blocks(memory, with_depth ? depth : NULL);
    if (error == 0 && with_depth)
        error = draw_depth(depth, output);
    PRINTF(error, "%s: scenes", name);
    if (error < 0)
        return;
    int colors = 0, depths = 0;
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            const int block = y / (2 * BLOCK) * BLOCKS + x / (2 * BLOCK);
            const unsigned int red = (block % 2 == 0 ? near_depth.word : far_depth.word) & 0xFF;
            const unsigned int drawn = output[y * SIZE + x];
            colors += memory[y * SIZE + x] == (with_depth && block % 2 != 0 ? WHITE : block_color(block));
            depths += drawn >= red - 1 && drawn <= red + 1;
        }
    }
    PRINTF(colors, "%s: right colors", name);
    if (with_depth)
        PRINTF(depths, "%s: right depths in the texture", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target_multisample(TARGET, TARGET, SCE_GXM_MULTISAMPLE_4X, &target);
    if (error == 0)
        error = render_create_target(SIZE, SIZE, &output_target);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    // The texture has one component, and the shader takes four
    static const SceGxmBlendInfo red_only
        = { SCE_GXM_COLOR_MASK_R,      SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FACTOR_ONE,
            SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO };
    program = render_color_program_multisample(NULL, SCE_GXM_MULTISAMPLE_4X, &error);
    red_program = render_texture_program(&red_only);
    PRINT("create the programs", program == NULL || red_program == NULL ? -1 : 0);
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          CASES * CASE_SURFACES * PIXELS * 4, &error);
    PRINT("allocate the memory", error);
    if (program == NULL || red_program == NULL || memory == NULL)
        test_exit();

    for (int i = 0; i < CASES; i++)
        run_case(i, memory + i * CASE_SURFACES * PIXELS);
    test_exit();
    return 0;
}
