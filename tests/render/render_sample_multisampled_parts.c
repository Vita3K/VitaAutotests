// Checks what textures sample from the depth and stencil of a multisampled scene, all of it or a part.
// The scenes have 64 by 64 pixels. With 2x multisampling that is 64 by 128 samples, and with 4x 128 by 128. The depth
// stencil surface is linear and DF32_S8 with a stride of 128 samples and force store on, in USER_RW_UNCACHE memory. A
// scene draws a value of its own over each quarter of 32 by 32 pixels, and is waited for. All samples of a pixel are
// the same, so it doesn't matter where they are.
// Value v is a depth of about v / 255 whose lowest byte is v, and a stencil of v. An F32 texture gives the shader the
// bytes of the depth, so its red is v, and a U8 texture of the stencil gives v too.
// Then each texture is drawn 1:1 with point filtering over an A8B8G8R8 output of 128 by 128 pixels, which only gets
// red. The textures are linear with the stride of the surface. They have all samples, the lower half, the right half,
// or 32 by 32 samples from (16, 48). The test prints how many output pixels have the value of their sample. The value
// of a depth can be 1 away.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define PIXELS 64
#define STRIDE 128
#define SAMPLES (STRIDE * STRIDE)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
// The depth, the stencil, the color surface of the scene, and the output
#define BLOCK_BYTES (SAMPLES * 4)
#define CASE_BYTES (4 * BLOCK_BYTES)

typedef struct multisample_case {
    const char *name;
    SceGxmMultisampleMode mode;
    // Of all samples
    int width, height;
} multisample_case;

static const multisample_case cases[] = {
    { "2x", SCE_GXM_MULTISAMPLE_2X, 64, 128 },
    { "4x", SCE_GXM_MULTISAMPLE_4X, 128, 128 },
};

// For the left and right quarter, first the upper ones
static const unsigned int values[2][2] = { { 0x40, 0x80 }, { 0xC0, 0x20 } };

static SceGxmRenderTarget *targets[COUNT(cases)], *output_target;
static SceGxmFragmentProgram *programs[COUNT(cases)], *red_program;

static float find_depth(unsigned int value) {
    union {
        float depth;
        unsigned int word;
    } bits = { value / 255.0f };
    bits.word = (bits.word & ~0xFFu) | value;
    return bits.depth;
}

static int init_color(SceGxmColorSurface *color, int size, SceGxmColorSurfaceScaleMode scale, volatile void *memory) {
    return sceGxmColorSurfaceInit(color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, scale,
                                  SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, size, size, size, (void *)memory);
}

static int draw_quarters(int index, volatile unsigned char *memory) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = init_color(&color, PIXELS, SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE, memory + 2 * BLOCK_BYTES);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, STRIDE, (void *)memory,
                                              (void *)(memory + BLOCK_BYTES));
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = render_begin_surface(targets[index], NULL, &color, &depth, PIXELS, PIXELS);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                              SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    const int half = PIXELS / 2;
    for (int y = 0; y < 2; y++) {
        for (int x = 0; x < 2; x++) {
            sceGxmSetFrontStencilRef(render_context, values[y][x]);
            render_rect(programs[index], x * half, y * half, (x + 1) * half, (y + 1) * half, find_depth(values[y][x]),
                        0xFFFFFFFF);
        }
    }
    return render_end_surface();
}

static void sample_part(const multisample_case *test, int stencil, const char *part, int first_x, int first_y,
                        int width, int height, volatile unsigned char *memory) {
    const char *kind = stencil ? "stencil" : "depth";
    const int bytes = stencil ? 1 : 4;
    volatile unsigned int *output = (volatile unsigned int *)(memory + 3 * BLOCK_BYTES);
    for (int i = 0; i < SAMPLES; i++)
        output[i] = 0;
    SceGxmTexture texture;
    SceGxmColorSurface color;
    int error = sceGxmTextureInitLinearStrided(
        &texture, (const void *)(memory + stencil * BLOCK_BYTES + (first_y * STRIDE + first_x) * bytes),
        stencil ? SCE_GXM_TEXTURE_FORMAT_U8_R : SCE_GXM_TEXTURE_FORMAT_F32_R, width, height, STRIDE * bytes);
    if (error == 0)
        error = init_color(&color, STRIDE, SCE_GXM_COLOR_SURFACE_SCALE_NONE, output);
    if (error == 0)
        error = render_begin_surface(output_target, NULL, &color, NULL, STRIDE, STRIDE);
    if (error == 0) {
        sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
        render_textured_rect(red_program, &texture, 0, 0, width, height, 0, 0, 1, 1);
        error = render_end_surface();
    }
    if (error < 0) {
        PRINTF(error, "%s, %s, %s: error", test->name, kind, part);
        return;
    }
    const unsigned int tolerance = stencil ? 0 : 1;
    int right = 0;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            const unsigned int value = values[(first_y + y) / (test->height / 2)][(first_x + x) / (test->width / 2)];
            const unsigned int pixel = output[y * STRIDE + x];
            right += pixel >= value - tolerance && pixel <= value + tolerance;
        }
    }
    PRINTF(right, "%s, %s, %s: right pixels of %d", test->name, kind, part, width * height);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(STRIDE, STRIDE, &output_target);
    for (unsigned int i = 0; i < COUNT(cases) && error == 0; i++)
        error = render_create_target_multisample(PIXELS, PIXELS, cases[i].mode, &targets[i]);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    // The textures have one component, and the shader takes four
    static const SceGxmBlendInfo red_only
        = { SCE_GXM_COLOR_MASK_R,      SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FACTOR_ONE,
            SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO };
    red_program = render_texture_program(&red_only);
    int has_programs = red_program != NULL;
    for (unsigned int i = 0; i < COUNT(cases); i++) {
        programs[i] = render_color_program_multisample(NULL, cases[i].mode, &error);
        has_programs &= programs[i] != NULL;
    }
    PRINT("create the programs", has_programs ? 0 : -1);
    volatile unsigned char *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, COUNT(cases) * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (!has_programs || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(cases); i++) {
        const multisample_case *test = &cases[i];
        volatile unsigned char *start = memory + i * CASE_BYTES;
        error = draw_quarters(i, start);
        PRINTF(error, "%s: draw the quarters", test->name);
        if (error < 0)
            continue;
        const int width = test->width, height = test->height;
        for (int stencil = 0; stencil < 2; stencil++) {
            sample_part(test, stencil, "all", 0, 0, width, height, start);
            sample_part(test, stencil, "lower half", 0, height / 2, width, height / 2, start);
            sample_part(test, stencil, "right half", width / 2, 0, width / 2, height, start);
            sample_part(test, stencil, "from (16, 48)", 16, 48, 32, 32, start);
        }
    }
    test_exit();
    return 0;
}
