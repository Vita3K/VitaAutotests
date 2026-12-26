// Checks what a texture samples when a scene drew depth over the memory of a color surface that was drawn before. The
// color surface is F32 with 64 by 64 pixels and gets 0.25. The next scene draws a depth of about 0.75 to all samples of
// a linear DF32 surface with 64 by 64 samples in the same memory, with no multisampling, 2x or 4x, and stores the depth
// or not. It draws its own color to other memory. Last, the depth is stored, the color is drawn again, and another
// scene loads and draws the depth but doesn't store it, so the memory still has the color. Then an F32 texture of that
// memory is drawn 1:1 with point filtering. The shader reads 32 bit floats, and an F16F16F16F16 surface gets their
// bits. The test prints how many of the 4096 output pixels have about the color, and how many about the depth.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "shader_code.h"
#include "test.h"

#define SIZE 64
#define SAMPLES (SIZE * SIZE)
#define BLOCK_BYTES (SAMPLES * 4)
// The color and depth, the color surface of the depth scene, and the output with 8 bytes per pixel
#define CASE_BYTES (4 * BLOCK_BYTES)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define DEPTH_BITS 0x3F4000C0

static const struct {
    const char *name;
    SceGxmMultisampleMode mode;
    // Of the scene
    int width, height;
} cases[] = {
    { "no multisampling", SCE_GXM_MULTISAMPLE_NONE, SIZE, SIZE },
    { "2x", SCE_GXM_MULTISAMPLE_2X, SIZE, SIZE / 2 },
    { "4x", SCE_GXM_MULTISAMPLE_4X, SIZE / 2, SIZE / 2 },
};

static SceGxmRenderTarget *target, *depth_targets[COUNT(cases)];
static SceGxmFragmentProgram *float_program, *texture_program, *depth_programs[COUNT(cases)];

static int draw_color(volatile unsigned char *memory) {
    SceGxmColorSurface color;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_F32_R, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                       SIZE, (void *)memory);
    if (error == 0)
        error = render_begin_surface(target, NULL, &color, NULL, SIZE, SIZE);
    if (error < 0)
        return error;
    // Red is 64 / 255, close to 0.25
    render_rect(float_program, 0, 0, SIZE, SIZE, 0.5f, 0xFF000040);
    return render_end_surface();
}

static int draw_depth(int index, int load, int store, volatile unsigned char *memory) {
    const int width = cases[index].width, height = cases[index].height;
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       cases[index].mode == SCE_GXM_MULTISAMPLE_NONE
                                           ? SCE_GXM_COLOR_SURFACE_SCALE_NONE
                                           : SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE,
                                       SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width, height, SIZE,
                                       (void *)(memory + BLOCK_BYTES));
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, (void *)memory, NULL);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, store ? SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED
                                                             : SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
    if (load)
        sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    error = render_begin_surface(depth_targets[index], NULL, &color, &depth, width, height);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    const union {
        unsigned int word;
        float depth;
    } bits = { DEPTH_BITS };
    render_rect(depth_programs[index], 0, 0, width, height, bits.depth, 0xFFFFFFFF);
    return render_end_surface();
}

static int sample(volatile unsigned char *memory, volatile float *output) {
    for (int i = 0; i < SAMPLES * 2; i++)
        output[i] = 2;
    SceGxmTexture texture;
    SceGxmColorSurface color;
    int error = sceGxmTextureInitLinear(&texture, (const void *)memory, SCE_GXM_TEXTURE_FORMAT_F32_R, SIZE, SIZE, 0);
    if (error == 0)
        error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, SIZE, SIZE,
                                       SIZE, (void *)output);
    if (error == 0)
        error = render_begin_surface(target, NULL, &color, NULL, SIZE, SIZE);
    if (error < 0)
        return error;
    sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    render_textured_rect(texture_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
    return render_end_surface();
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(SIZE, SIZE, &target);
    for (unsigned int i = 0; i < COUNT(cases) && error == 0; i++)
        error = render_create_target_multisample(cases[i].width, cases[i].height, cases[i].mode, &depth_targets[i]);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    static shader_code shader;
    texture_program = shader_texture(&shader, SHADER_READ_FLOAT, &error);
    float_program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_FLOAT, &error);
    int has_programs = texture_program != NULL && float_program != NULL;
    for (unsigned int i = 0; i < COUNT(cases); i++) {
        depth_programs[i] = render_color_program_multisample(NULL, cases[i].mode, &error);
        has_programs &= depth_programs[i] != NULL;
    }
    PRINT("create the programs", has_programs ? 0 : -1);
    volatile unsigned char *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 3 * COUNT(cases) * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (!has_programs || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < 3 * COUNT(cases); i++) {
        const int index = i / 3, order = i % 3;
        static const char *const names[] = { "stored", "not stored", "stored before the color" };
        const char *stored = names[order];
        volatile unsigned char *surface = memory + i * CASE_BYTES;
        volatile float *output = (volatile float *)(surface + 2 * BLOCK_BYTES);
        error = draw_color(surface);
        if (error == 0)
            error = draw_depth(index, 0, order != 1, surface);
        if (error == 0 && order == 2)
            error = draw_color(surface);
        if (error == 0 && order == 2)
            error = draw_depth(index, 1, 0, surface);
        if (error == 0)
            error = sample(surface, output);
        PRINTF(error, "%s, %s: draw", cases[index].name, stored);
        int color = 0, depth = 0;
        for (int j = 0; j < SAMPLES; j++) {
            const float red = output[j * 2];
            color += red > 0.249f && red < 0.253f;
            depth += red > 0.749f && red < 0.751f;
        }
        PRINTF(color, "%s, %s: pixels with the color", cases[index].name, stored);
        PRINTF(depth, "%s, %s: pixels with the depth", cases[index].name, stored);
    }
    test_exit();
    return 0;
}
