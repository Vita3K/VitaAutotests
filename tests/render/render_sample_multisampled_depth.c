// Checks that a texture samples the depth of a multisampled scene, also when something else used its memory.
// The depth stencil surface is linear and DF32_S8 with a stride of 64, in USER_RW_UNCACHE memory that is new for each
// case. The scenes have 64 by 64 pixels, so one without multisampling has 64 by 64 samples, and one with 2x has 64 by
// 128. Each scene has force store on, draws one depth over all of its surface, and is waited for. The CPU writes to the
// depth of all 64 by 128 samples while no scene runs. The cases are what uses the memory, in order:
// - "multisampled": a 2x scene
// - "CPU, multisampled": the CPU, then a 2x scene
// - "single, CPU, multisampled": a scene without multisampling, the CPU, then a 2x scene
// - "single, CPU, multisampled, CPU": the same, then the CPU again
// - "multisampled, stencil": a 2x scene, then one without multisampling that loads and stores an S8 surface on the same
//   stencil, and draws without writing depth
// - "multisampled, no draws": a 2x scene, then one without multisampling that draws nothing
// - "CPU, multisampled, no draws, stencil": the CPU, a 2x scene, the one that draws nothing, then the stencil one
// Then a scene draws an F32 texture of 64 by 128 pixels of the depth, 1:1 with point filtering over an A8B8G8R8 output,
// where it writes only red. The test prints how many output pixels have the depth that was written last, at most 1 off.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 64
#define ROWS 64
#define ALL_ROWS (2 * ROWS)
#define MAX_WRITES 4
// Room for the depth of all samples, for their stencil, for the color surface of the scenes that draw it, or for the
// output
#define BLOCK_BYTES (WIDTH * ALL_ROWS * 4)
#define CASE_BYTES (4 * BLOCK_BYTES)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

typedef enum { NOTHING, SINGLE, MULTISAMPLED, STENCIL, NO_DRAWS, CPU } writer;

typedef struct depth_case {
    const char *name;
    writer writers[MAX_WRITES];
} depth_case;

static const depth_case cases[] = {
    { "multisampled", { MULTISAMPLED } },
    { "CPU, multisampled", { CPU, MULTISAMPLED } },
    { "single, CPU, multisampled", { SINGLE, CPU, MULTISAMPLED } },
    { "single, CPU, multisampled, CPU", { SINGLE, CPU, MULTISAMPLED, CPU } },
    { "multisampled, stencil", { MULTISAMPLED, STENCIL } },
    { "multisampled, no draws", { MULTISAMPLED, NO_DRAWS } },
    { "CPU, multisampled, no draws, stencil", { CPU, MULTISAMPLED, NO_DRAWS, STENCIL } },
};

// The depth of each write, about 0.25, 0.5, 0.75 and 0.125. The lowest byte is the depth times 255, at most 1 off, so
// it doesn't matter how the shader gets a float.
static const unsigned int depths[MAX_WRITES] = { 0x3E800040, 0x3F000080, 0x3F4000C0, 0x3E000020 };

static SceGxmRenderTarget *target, *multisampled_target, *output_target;
static SceGxmFragmentProgram *program, *multisampled_program, *red_program;

static int init_color(SceGxmColorSurface *surface, int rows, SceGxmColorSurfaceScaleMode scale, volatile void *memory) {
    return sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, scale,
                                  SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH, rows, WIDTH, (void *)memory);
}

static int draw(writer writer, unsigned int word, volatile unsigned char *memory) {
    const int multisampled = writer == MULTISAMPLED;
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = init_color(&color, ROWS,
                           multisampled ? SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE : SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                           memory + 2 * BLOCK_BYTES);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&depth,
                                              writer == STENCIL ? SCE_GXM_DEPTH_STENCIL_FORMAT_S8
                                                                : SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, WIDTH,
                                              writer == STENCIL ? NULL : (void *)memory,
                                              (void *)(memory + BLOCK_BYTES));
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    if (writer == STENCIL)
        sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    error = render_begin_surface(multisampled ? multisampled_target : target, NULL, &color, &depth, WIDTH, ROWS);
    if (error < 0)
        return error;
    if (writer == NO_DRAWS)
        return render_end_surface();
    sceGxmSetFrontDepthWriteEnable(render_context, writer == STENCIL ? SCE_GXM_DEPTH_WRITE_DISABLED
                                                                     : SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    union {
        unsigned int word;
        float value;
    } bits = { word };
    render_rect(multisampled ? multisampled_program : program, 0, 0, WIDTH, ROWS, bits.value, 0xFFFFFFFF);
    return render_end_surface();
}

static int sample_depth(volatile unsigned char *memory, volatile unsigned int *output) {
    SceGxmTexture texture;
    SceGxmColorSurface color;
    int error = sceGxmTextureInitLinear(&texture, (const void *)memory, SCE_GXM_TEXTURE_FORMAT_F32_R, WIDTH, ALL_ROWS,
                                        0);
    if (error == 0)
        error = init_color(&color, ALL_ROWS, SCE_GXM_COLOR_SURFACE_SCALE_NONE, output);
    if (error == 0)
        error = render_begin_surface(output_target, NULL, &color, NULL, WIDTH, ALL_ROWS);
    if (error < 0)
        return error;
    sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    render_textured_rect(red_program, &texture, 0, 0, WIDTH, ALL_ROWS, 0, 0, 1, 1);
    return render_end_surface();
}

static void run_case(const depth_case *test, volatile unsigned char *memory) {
    int error = 0;
    unsigned int word = 0;
    for (int i = 0; i < MAX_WRITES && error == 0 && test->writers[i] != NOTHING; i++) {
        if (test->writers[i] != STENCIL && test->writers[i] != NO_DRAWS)
            word = depths[i];
        if (test->writers[i] == CPU) {
            for (int j = 0; j < WIDTH * ALL_ROWS; j++)
                ((volatile unsigned int *)memory)[j] = word;
        } else {
            error = draw(test->writers[i], word, memory);
        }
    }
    const unsigned int red = word & 0xFF;
    volatile unsigned int *output = (volatile unsigned int *)(memory + 3 * BLOCK_BYTES);
    for (int i = 0; i < WIDTH * ALL_ROWS; i++)
        output[i] = 0;
    if (error == 0)
        error = sample_depth(memory, output);
    PRINTF(error, "%s: scenes", test->name);
    if (error < 0)
        return;
    int right = 0;
    for (int i = 0; i < WIDTH * ALL_ROWS; i++)
        right += output[i] >= red - 1 && output[i] <= red + 1;
    PRINTF(right, "%s: right pixels", test->name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int created = render_create_target(WIDTH, ROWS, &target);
    if (created == 0)
        created = render_create_target_multisample(WIDTH, ROWS, SCE_GXM_MULTISAMPLE_2X, &multisampled_target);
    if (created == 0)
        created = render_create_target(WIDTH, ALL_ROWS, &output_target);
    PRINT("create the render targets", created);
    // An F32 texture has one component, and the shader takes four
    static const SceGxmBlendInfo red_only
        = { SCE_GXM_COLOR_MASK_R,      SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FACTOR_ONE,
            SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO };
    int error = 0;
    program = render_color_program(NULL);
    multisampled_program = render_color_program_multisample(NULL, SCE_GXM_MULTISAMPLE_2X, &error);
    red_program = render_texture_program(&red_only);
    const int has_programs = program != NULL && multisampled_program != NULL && red_program != NULL;
    PRINT("create the programs", has_programs ? 0 : -1);
    volatile unsigned char *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, COUNT(cases) * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (created < 0 || !has_programs || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(cases); i++)
        run_case(&cases[i], memory + i * CASE_BYTES);
    test_exit();
    return 0;
}
