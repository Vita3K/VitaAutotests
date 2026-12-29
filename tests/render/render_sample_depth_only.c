// Checks that a texture samples the depth of a scene without a color surface, for each multisample mode.
// The render target has 64 by 64 pixels, so the depth has 64 by 64 samples without multisampling, 64 by 128 with 2x
// and 128 by 128 with 4x. The surfaces are linear, in USER_RW_UNCACHE memory that is new for each case. The depth
// surface is DF32 with a stride of its columns and has force store on.
// The scene draws 16 blocks of 16 by 16 pixels with four different depths. All edges are between pixels, so all
// samples of a pixel are the same. It runs once with a fragment program and once with the fragment program disabled.
// Then a scene draws an F32 texture of all samples 1:1 with point filtering over an A8B8G8R8 output, where it writes
// only red. The test prints how many output pixels have the depth of their block, at most 1 off.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define TARGET 64
#define BLOCKS 4
#define BLOCK (TARGET / BLOCKS)
#define MAX_SAMPLES (4 * TARGET * TARGET)
// The depth and the output
#define CASE_WORDS (2 * MAX_SAMPLES)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static const struct {
    const char *name;
    SceGxmMultisampleMode mode;
    unsigned int columns, rows;
} modes[] = {
    { "none", SCE_GXM_MULTISAMPLE_NONE, TARGET, TARGET },
    { "2x", SCE_GXM_MULTISAMPLE_2X, TARGET, 2 * TARGET },
    { "4x", SCE_GXM_MULTISAMPLE_4X, 2 * TARGET, 2 * TARGET },
};

// About 0.25, 0.5, 0.75 and 0.125. The lowest byte is the depth times 255, at most 1 off, so it doesn't matter how the
// shader gets a float.
static const unsigned int depths[] = { 0x3E800040, 0x3F000080, 0x3F4000C0, 0x3E000020 };

static SceGxmRenderTarget *targets[COUNT(modes)], *output_targets[COUNT(modes)];
static SceGxmFragmentProgram *programs[COUNT(modes)], *red_program;

static unsigned int block_depth(unsigned int x, unsigned int y) {
    return depths[(y * 2 + x) % COUNT(depths)];
}

static int draw_depth(unsigned int mode, int has_program, volatile unsigned int *memory) {
    SceGxmDepthStencilSurface depth;
    int error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, modes[mode].columns,
                                              (void *)memory, NULL);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = render_begin_surface(targets[mode], NULL, NULL, &depth, TARGET, TARGET);
    if (error < 0) {
        // This clears the error for the next scene
        render_end_surface();
        return error;
    }
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    if (!has_program)
        sceGxmSetFrontFragmentProgramEnable(render_context, SCE_GXM_FRAGMENT_PROGRAM_DISABLED);
    for (unsigned int y = 0; y < BLOCKS; y++) {
        for (unsigned int x = 0; x < BLOCKS; x++) {
            union {
                unsigned int word;
                float value;
            } bits = { block_depth(x, y) };
            render_rect(programs[mode], x * BLOCK, y * BLOCK, (x + 1) * BLOCK, (y + 1) * BLOCK, bits.value, 0xFFFFFFFF);
        }
    }
    sceGxmSetFrontFragmentProgramEnable(render_context, SCE_GXM_FRAGMENT_PROGRAM_ENABLED);
    return render_end_surface();
}

static int sample_depth(unsigned int mode, volatile unsigned int *memory, volatile unsigned int *output) {
    const unsigned int columns = modes[mode].columns, rows = modes[mode].rows;
    SceGxmTexture texture;
    SceGxmColorSurface color;
    int error = sceGxmTextureInitLinear(&texture, (const void *)memory, SCE_GXM_TEXTURE_FORMAT_F32_R, columns, rows, 0);
    if (error == 0)
        error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, columns,
                                       rows, columns, (void *)output);
    if (error < 0)
        return error;
    error = render_begin_surface(output_targets[mode], NULL, &color, NULL, columns, rows);
    if (error < 0) {
        render_end_surface();
        return error;
    }
    sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    render_textured_rect(red_program, &texture, 0, 0, columns, rows, 0, 0, 1, 1);
    return render_end_surface();
}

static void run_case(unsigned int mode, int has_program, volatile unsigned int *memory) {
    const char *program = has_program ? "with a program" : "program disabled";
    const unsigned int columns = modes[mode].columns, rows = modes[mode].rows;
    volatile unsigned int *output = memory + MAX_SAMPLES;
    int error = draw_depth(mode, has_program, memory);
    if (error == 0)
        error = sample_depth(mode, memory, output);
    PRINTF(error, "%s, %s: scenes", modes[mode].name, program);
    if (error < 0)
        return;
    int right = 0;
    for (unsigned int y = 0; y < rows; y++) {
        for (unsigned int x = 0; x < columns; x++) {
            const unsigned int red = block_depth(x * BLOCKS / columns, y * BLOCKS / rows) & 0xFF;
            const unsigned int pixel = output[y * columns + x];
            right += pixel >= red - 1 && pixel <= red + 1;
        }
    }
    PRINTF(right, "%s, %s: right pixels", modes[mode].name, program);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int created = 0;
    int error = 0;
    int has_programs = 1;
    for (unsigned int i = 0; i < COUNT(modes) && created == 0; i++) {
        created = render_create_target_multisample(TARGET, TARGET, modes[i].mode, &targets[i]);
        if (created == 0)
            created = render_create_target(modes[i].columns, modes[i].rows, &output_targets[i]);
        programs[i] = render_color_program_multisample(NULL, modes[i].mode, &error);
        has_programs &= programs[i] != NULL;
    }
    PRINT("create the render targets", created);
    // An F32 texture has one component, and the shader takes four
    static const SceGxmBlendInfo red_only
        = { SCE_GXM_COLOR_MASK_R,      SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FACTOR_ONE,
            SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO };
    red_program = render_texture_program(&red_only);
    has_programs &= red_program != NULL;
    PRINT("create the programs", has_programs ? 0 : -1);
    const unsigned int case_count = 2 * COUNT(modes);
    volatile unsigned int *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, case_count * CASE_WORDS * 4, &error);
    PRINT("allocate the memory", error);
    if (created < 0 || !has_programs || memory == NULL)
        test_exit();
    for (unsigned int i = 0; i < case_count * CASE_WORDS; i++)
        memory[i] = 0;

    for (unsigned int i = 0; i < case_count; i++)
        run_case(i / 2, i % 2 == 0, memory + i * CASE_WORDS);
    test_exit();
    return 0;
}
