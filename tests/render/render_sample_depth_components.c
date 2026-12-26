// Checks that a texture of 24 bit depth gives the depth as red after a texture of another depth surface gave zero.
// Scenes draw a depth of 0.5 to all samples of a linear D16 and a linear S8D24 surface of 64 by 64. Two draws use the
// same texture unit after each other: the D16 as U16 with its value in alpha and zero in the colors, then the S8D24 as
// X8U24. Both textures are the lower right 32 by 32 samples and are drawn 1:1 with point filtering. The shader reads
// 32 bit floats, since 24 bits don't fit in half floats, and an F16F16F16F16 surface gets the bits of red and green.
// The test prints how many of the 1024 pixels have a red of zero, and how many have about 0.5.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "shader_code.h"
#include "test.h"

#define SIZE 64
#define PART 32
#define SURFACE_BYTES (SIZE * SIZE * 8)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static const struct {
    const char *name;
    SceGxmDepthStencilFormat format;
    SceGxmTextureFormat texture;
    int bytes;
} cases[] = {
    { "D16 as U16 in alpha", SCE_GXM_DEPTH_STENCIL_FORMAT_D16, SCE_GXM_TEXTURE_FORMAT_U16_R000, 2 },
    { "S8D24 as X8U24", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, SCE_GXM_TEXTURE_FORMAT_X8U24_SD, 4 },
};

static SceGxmRenderTarget *target;

static int begin(volatile unsigned char *pixels, SceGxmColorFormat format, const SceGxmDepthStencilSurface *depth) {
    SceGxmColorSurface color;
    const int error = sceGxmColorSurfaceInit(&color, format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                             SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                             format == SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR
                                                 ? SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT
                                                 : SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                             SIZE, SIZE, SIZE, (void *)pixels);
    return error < 0 ? error : render_begin_surface(target, NULL, &color, depth, SIZE, SIZE);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", error);
    if (error < 0)
        test_exit();
    SceGxmFragmentProgram *color_program = render_color_program(NULL);
    static shader_code shader;
    SceGxmFragmentProgram *texture_program = shader_texture(&shader, SHADER_READ_FLOAT, &error);
    PRINT("create the programs", color_program == NULL || texture_program == NULL ? -1 : 0);
    // The depth surfaces, the color surface of their scenes and the outputs
    volatile unsigned char *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                           (2 * COUNT(cases) + 1) * SURFACE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (color_program == NULL || texture_program == NULL || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(cases); i++) {
        SceGxmDepthStencilSurface depth;
        error = sceGxmDepthStencilSurfaceInit(&depth, cases[i].format, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE,
                                              (void *)(memory + i * SURFACE_BYTES), NULL);
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
        if (error == 0)
            error = begin(memory + 2 * COUNT(cases) * SURFACE_BYTES, SCE_GXM_COLOR_FORMAT_A8B8G8R8, &depth);
        if (error == 0) {
            sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
            sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
            render_rect(color_program, 0, 0, SIZE, SIZE, 0.5f, 0xFFFFFFFF);
            error = render_end_surface();
        }
        PRINTF(error, "%s: draw the depth", cases[i].name);
    }
    for (unsigned int i = 0; i < COUNT(cases); i++) {
        volatile float *output = (volatile float *)(memory + (COUNT(cases) + i) * SURFACE_BYTES);
        for (int j = 0; j < SIZE * SIZE * 2; j++)
            output[j] = 2;
        SceGxmTexture texture;
        const int first = (SIZE - PART) * SIZE + SIZE - PART;
        error = sceGxmTextureInitLinearStrided(
            &texture, (const void *)(memory + i * SURFACE_BYTES + first * cases[i].bytes), cases[i].texture, PART, PART,
            SIZE * cases[i].bytes);
        if (error == 0)
            error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
        if (error == 0)
            error = begin((volatile unsigned char *)output, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR, NULL);
        if (error == 0) {
            render_textured_rect(texture_program, &texture, 0, 0, PART, PART, 0, 0, 1, 1);
            error = render_end_surface();
        }
        PRINTF(error, "%s: draw the texture", cases[i].name);
        int zero = 0, half = 0;
        for (int y = 0; y < PART; y++) {
            for (int x = 0; x < PART; x++) {
                const float red = output[(y * SIZE + x) * 2];
                zero += red == 0;
                half += red > 0.499f && red < 0.501f;
            }
        }
        PRINTF(zero, "%s: pixels with zero", cases[i].name);
        PRINTF(half, "%s: pixels with half", cases[i].name);
    }
    test_exit();
    return 0;
}
