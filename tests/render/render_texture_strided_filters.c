// Which filter a linear strided texture has when it is drawn smaller. It has part of its stride where other textures
// have their min filter, so its mag filter counts for both.
//
// Each texture has 128 by 128 texels, where every second column is 0 and the others are the largest value, or 1 for the
// float format. All strides have the bits of a linear min filter. The texture is drawn over 6 by 6 pixels, so no pixel
// is in the middle of a texel. The shader reads 32 bit floats, and a linear F16F16F16F16 surface gets their bits.
// It prints how many of the 36 pixels have the value of a column, and how many have one between them.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "shader_code.h"
#include "test.h"

#define SIZE 128
#define PIXELS 6
#define WIDTH 32
#define HEIGHT 32
#define BLOCK_SIZE (64 * 1024)

static const struct {
    const char *name;
    SceGxmTextureFormat format;
    int bytes, stride;
    unsigned int one;
} formats[] = {
    { "U8", SCE_GXM_TEXTURE_FORMAT_U8_RRRR, 1, 152, 0xFF },
    { "U16", SCE_GXM_TEXTURE_FORMAT_U16_RRRR, 2, 280, 0xFFFF },
    { "U8U8U8U8", SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 4, 536, 0xFFFFFFFF },
    { "F32", SCE_GXM_TEXTURE_FORMAT_F32_RRRR, 4, 536, 0x3F800000 },
};

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    float *pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the surface memory", error);
    SceGxmRenderTarget *target;
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    static shader_code shader;
    SceGxmFragmentProgram *program = shader_texture(&shader, SHADER_READ_FLOAT, &error);
    PRINT("make the program", error);
    if (pixels == NULL || created < 0 || program == NULL)
        test_exit();
    SceGxmColorSurface surface;
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR,
                                            SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                            SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, WIDTH, HEIGHT, WIDTH, pixels);
    PRINT("initialize the surface", init);

    for (unsigned int i = 0; i < 2 * sizeof(formats) / sizeof(formats[0]); i++) {
        const int index = i / 2, linear = i & 1;
        const char *name = formats[index].name, *filter = linear ? "linear" : "point";
        unsigned char *texels = render_texture_memory(SIZE * formats[index].stride);
        memset(texels, 0, SIZE * formats[index].stride);
        for (int y = 0; y < SIZE; y++) {
            for (int x = 1; x < SIZE; x += 2)
                memcpy(texels + y * formats[index].stride + x * formats[index].bytes, &formats[index].one,
                       formats[index].bytes);
        }
        SceGxmTexture texture;
        int result = sceGxmTextureInitLinearStrided(&texture, texels, formats[index].format, SIZE, SIZE,
                                                    formats[index].stride);
        if (result >= 0)
            result = sceGxmTextureSetMagFilter(&texture,
                                               linear ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT);
        PRINTF(result, "%s, %s: set up the texture", name, filter);
        if (result < 0)
            continue;
        memset(pixels, 0x5A, BLOCK_SIZE);
        const int begin = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
        if (begin >= 0)
            render_textured_rect(program, &texture, 0, 0, PIXELS, PIXELS, 0, 0, 1, 1);
        const int end = render_end_surface();
        PRINTF(begin < 0 ? begin : end, "%s, %s: draw", name, filter);
        int column = 0, between = 0;
        for (int y = 0; y < PIXELS; y++) {
            for (int x = 0; x < PIXELS; x++) {
                const float value = ((const volatile float *)pixels)[(y * WIDTH + x) * 2];
                column += value == 0 || value == 1;
                between += value > 0.1f && value < 0.9f;
            }
        }
        PRINTF(column, "%s, %s: pixels with the value of a column", name, filter);
        PRINTF(between, "%s, %s: pixels with a value between them", name, filter);
    }
    test_exit();
    return 0;
}
