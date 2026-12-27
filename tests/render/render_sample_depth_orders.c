// Red and green of a texture of depth, for each component order that has all four components.
//
// A scene draws a depth of 0.5 over a linear depth surface of 32 by 32 samples. Another scene draws a texture of it 1:1
// with point filters. The shader reads 32 bit floats, and an F16F16F16F16 surface gets the bits of red and green. Then
// the CPU copies the depth to other memory, and a third scene does the same with the copy.
// The test prints 0, 1 or the depth for both components, and whether all pixels and the copy give the same,
// at most one step of D16 away for the copy.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "shader_code.h"
#include "test.h"

#define SIZE 32
#define PIXELS (SIZE * SIZE)
#define BLOCK_SIZE (64 * 1024)
// 0.5 is between two values of D16
#define D16_STEP (1.0f / 65535)
#define COUNT(array) (int)(sizeof(array) / sizeof((array)[0]))

static const struct {
    const char *name;
    unsigned int swizzle;
} orders[] = {
    { "000R", SCE_GXM_TEXTURE_SWIZZLE1_000R }, { "111R", SCE_GXM_TEXTURE_SWIZZLE1_111R },
    { "RRRR", SCE_GXM_TEXTURE_SWIZZLE1_RRRR }, { "0RRR", SCE_GXM_TEXTURE_SWIZZLE1_0RRR },
    { "1RRR", SCE_GXM_TEXTURE_SWIZZLE1_1RRR }, { "R000", SCE_GXM_TEXTURE_SWIZZLE1_R000 },
    { "R111", SCE_GXM_TEXTURE_SWIZZLE1_R111 },
};

static const struct {
    const char *name;
    SceGxmDepthStencilFormat depth;
    unsigned int texture;
    int bytes;
} formats[] = {
    { "D16 as U16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16, SCE_GXM_TEXTURE_BASE_FORMAT_U16, 2 },
    { "DF32 as F32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, SCE_GXM_TEXTURE_BASE_FORMAT_F32, 4 },
};

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_program, *texture_program;
static volatile unsigned char *depth_memory, *copy;
static volatile float *output;

static int begin_scene(const SceGxmDepthStencilSurface *depth) {
    SceGxmColorSurface color;
    const int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR,
                                             SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                             SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, SIZE, SIZE, SIZE, (void *)output);
    return error < 0 ? error : render_begin_surface(target, NULL, &color, depth, SIZE, SIZE);
}

static int draw_depth(SceGxmDepthStencilFormat format) {
    SceGxmDepthStencilSurface depth;
    int error = sceGxmDepthStencilSurfaceInit(&depth, format, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE,
                                              (void *)depth_memory, NULL);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = begin_scene(&depth);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    render_rect(color_program, 0, 0, SIZE, SIZE, 0.5f, 0xFFFFFFFF);
    return render_end_surface();
}

// Gives red and green of the first pixel, and whether all are the same
static int sample(const volatile void *memory, unsigned int format, float pixel[2], int *same) {
    SceGxmTexture texture;
    int error = sceGxmTextureInitLinear(&texture, (const void *)memory, (SceGxmTextureFormat)format, SIZE, SIZE, 0);
    if (error < 0)
        return error;
    sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    // No texture gives this value
    for (int i = 0; i < PIXELS * 2; i++)
        output[i] = 2;
    error = begin_scene(NULL);
    if (error < 0)
        return error;
    render_textured_rect(texture_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
    error = render_end_surface();
    pixel[0] = output[0];
    pixel[1] = output[1];
    *same = 1;
    for (int i = 0; i < PIXELS; i++)
        *same &= output[i * 2] == pixel[0] && output[i * 2 + 1] == pixel[1];
    return error;
}

static const char *component_name(float value) {
    return value == 0 ? "0" : value == 1 ? "1" : value > 0.499f && value < 0.501f ? "depth" : "other";
}

static void run_case(int format, int order) {
    int error = draw_depth(formats[format].depth);
    const unsigned int texture = formats[format].texture | orders[order].swizzle;
    float pixel[2] = { 0 }, copied[2] = { 0 };
    int same = 0, copy_same = 0;
    if (error == 0)
        error = sample(depth_memory, texture, pixel, &same);
    if (error == 0) {
        for (int i = 0; i < PIXELS * formats[format].bytes; i++)
            copy[i] = depth_memory[i];
        error = sample(copy, texture, copied, &copy_same);
    }
    if (error < 0) {
        PRINTF(error, "%s %s: error", formats[format].name, orders[order].name);
        return;
    }
    const char *red = component_name(pixel[0]), *green = component_name(pixel[1]);
    for (int i = 0; i < 2; i++)
        copy_same &= copied[i] - pixel[i] <= D16_STEP && pixel[i] - copied[i] <= D16_STEP;
    char line[128];
    const int length = sceClibSnprintf(line, sizeof(line), "%s %s: red %s, green %s, %s, %s\n", formats[format].name,
                                       orders[order].name, red, green, same ? "all pixels" : "not all pixels",
                                       copy_same ? "the copy too" : "the copy differs");
    test_output(line, length);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    depth_memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    color_program = render_color_program(NULL);
    static shader_code shader;
    texture_program = shader_texture(&shader, SHADER_READ_FLOAT, &error);
    PRINT("create the programs", color_program == NULL || texture_program == NULL ? -1 : 0);
    if (depth_memory == NULL || created < 0 || color_program == NULL || texture_program == NULL)
        test_exit();
    copy = depth_memory + PIXELS * 4;
    output = (volatile float *)(copy + PIXELS * 4);

    for (int i = 0; i < COUNT(formats); i++)
        for (int j = 0; j < COUNT(orders); j++)
            run_case(i, j);
    test_exit();
    return 0;
}
