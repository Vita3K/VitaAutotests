// What a shader gets from the texture formats of 32 bit integers when it reads the texels as they are. The 32 bit float
// formats with the same texels are there to compare.
//
// Each texture has 9 by 1 texels with point filters and is drawn over 9 by 1 pixels of a linear F16F16F16F16 surface,
// which gets the first 64 bits of each read as they are. The texels are the bits of a few floats and integers.
// It prints the first 32 bits of each pixel, and the other 32 too for the formats with two channels, whose second
// channel has the texels in the opposite order.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "shader_code.h"
#include "test.h"

#define TEXELS 9
#define WIDTH 32
#define HEIGHT 32
#define BLOCK_SIZE (64 * 1024)

static const struct {
    const char *name;
    SceGxmTextureFormat format;
    int channels;
} formats[] = {
    { "F32", SCE_GXM_TEXTURE_FORMAT_F32_RRRR, 1 },       { "U32", SCE_GXM_TEXTURE_FORMAT_U32_RRRR, 1 },
    { "S32", SCE_GXM_TEXTURE_FORMAT_S32_RRRR, 1 },       { "F32F32", SCE_GXM_TEXTURE_FORMAT_F32F32_GRGR, 2 },
    { "U32U32", SCE_GXM_TEXTURE_FORMAT_U32U32_GRGR, 2 },
};

static const struct {
    const char *name;
    unsigned int bits;
} texels[TEXELS] = {
    { "0", 0 },
    { "the bits of 0.25", 0x3E800000 },
    { "the bits of 0.5", 0x3F000000 },
    { "the bits of 0.75", 0x3F400000 },
    { "the bits of 1", 0x3F800000 },
    { "the bits of -1", 0xBF800000 },
    { "1", 1 },
    { "255", 255 },
    { "-1", 0xFFFFFFFF },
};

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    unsigned int *pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the surface memory", error);
    SceGxmRenderTarget *target;
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    static shader_code shader;
    SceGxmFragmentProgram *program = shader_texture(&shader, SHADER_READ_BITS, &error);
    PRINT("make the program", error);
    if (pixels == NULL || created < 0 || program == NULL)
        test_exit();
    SceGxmColorSurface surface;
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR,
                                            SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                            SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, WIDTH, HEIGHT, WIDTH, pixels);
    PRINT("initialize the surface", init);

    for (unsigned int i = 0; i < sizeof(formats) / sizeof(formats[0]); i++) {
        const char *name = formats[i].name;
        const int channels = formats[i].channels;
        unsigned int *data = render_texture_memory(TEXELS * channels * sizeof(*data));
        for (int x = 0; x < TEXELS; x++) {
            data[x * channels] = texels[x].bits;
            if (channels == 2)
                data[x * channels + 1] = texels[TEXELS - 1 - x].bits;
        }
        SceGxmTexture texture;
        const int result = sceGxmTextureInitLinear(&texture, data, formats[i].format, TEXELS, 1, 0);
        PRINTF(result, "%s: set up the texture", name);
        memset(pixels, 0x5A, BLOCK_SIZE);
        const int begin = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
        if (begin >= 0)
            render_textured_rect(program, &texture, 0, 0, TEXELS, 1, 0, 0, 1, 1);
        const int end = render_end_surface();
        PRINTF(begin < 0 ? begin : end, "%s: draw", name);
        for (int channel = 0; channel < channels; channel++) {
            for (int x = 0; x < TEXELS; x++) {
                const int pixel = channel ? TEXELS - 1 - x : x;
                PRINTF(pixels[pixel * 2 + channel], "%s: %s of %s", name, channel ? "green" : "red",
                       texels[x].name);
            }
        }
    }
    test_exit();
    return 0;
}
