// Which texture formats the GPU filters: a texture with linear filters in each format, drawn 16 times larger.
//
// The texture has 8 by 8 texels, where every second column is 0 and the others are the largest value, or 1 for the
// float formats. The formats of 32 bit integers have the bits of a float 1, and the shader reads their bits. It reads
// the others as 32 bit floats. Each format is used once with a linear and once with a swizzled layout. It is drawn
// over 128 by 8 pixels of a linear F16F16F16F16 surface, which gets the first 64 bits of each read as they are. With a
// filter the pixels between two columns get values between both, without one each pixel is one of the texels.
// It prints for each format whether the middle of each column has its value and whether pixels are between both.
// Then each format is used with the mip filter on, in a texture whose first level is 0 and whose second level has the
// largest value. It is drawn a bit smaller, so the level of detail is about 0.3, and a mip filter gives values between
// the two levels. It prints whether all pixels have such a value, and whether all have the one of the first level.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "shader_code.h"
#include "test.h"

#define SIZE 8
#define SCALE 16
#define WIDTH (SIZE * SCALE)
#define HEIGHT 32
#define BLOCK_SIZE (64 * 1024)

typedef struct format {
    const char *name;
    SceGxmTextureFormat format;
    int bytes;
    unsigned int one[2]; // The largest value or 1, repeated in a texel of 8 bytes
    shader_read read;
} format;

#define F(name, bytes, low, high) { #name, SCE_GXM_TEXTURE_FORMAT_##name, bytes, { low, high }, SHADER_READ_FLOAT }
#define I(name, bytes, low, high) { #name, SCE_GXM_TEXTURE_FORMAT_##name, bytes, { low, high }, SHADER_READ_BITS }

static const format formats[] = {
    F(U8_RRRR, 1, 0xFF, 0),
    F(S8_RRRR, 1, 0x7F, 0),
    F(U8U8U8U8_ABGR, 4, 0xFFFFFFFF, 0),
    F(U5U6U5_RGB, 2, 0xFFFF, 0),
    F(U16_RRRR, 2, 0xFFFF, 0),
    F(S16_RRRR, 2, 0x7FFF, 0),
    F(F16_RRRR, 2, 0x3C00, 0),
    F(U16U16_GRGR, 4, 0xFFFFFFFF, 0),
    F(F16F16_GRGR, 4, 0x3C003C00, 0),
    F(U2F10F10F10_ABGR, 4, 0xDE0781E0, 0),
    F(F10F11F11_BGR, 4, 0x781E03C0, 0),
    F(SE5M9M9M9_BGR, 4, 0x84020100, 0),
    F(U16U16U16U16_ABGR, 8, 0xFFFFFFFF, 0xFFFFFFFF),
    F(F16F16F16F16_ABGR, 8, 0x3C003C00, 0x3C003C00),
    F(F32_RRRR, 4, 0x3F800000, 0),
    F(F32M_RRRR, 4, 0x3F800000, 0),
    F(X8U24_SD, 4, 0x00FFFFFF, 0),
    F(U24X8_DS, 4, 0xFFFFFF00, 0),
    I(U32_RRRR, 4, 0x3F800000, 0),
    I(S32_RRRR, 4, 0x3F800000, 0),
    F(F32F32_GRGR, 8, 0x3F800000, 0x3F800000),
    I(U32U32_GRGR, 8, 0x3F800000, 0x3F800000),
};
#define FORMATS ((int)(sizeof(formats) / sizeof(formats[0])))

// Where the texel at (x, y) of a swizzled texture is. The bits of both take turns, y first.
static int swizzled(int x, int y) {
    int index = 0;
    for (int bit = 0; bit < 3; bit++)
        index |= ((y >> bit & 1) << (bit * 2)) | ((x >> bit & 1) << (bit * 2 + 1));
    return index;
}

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
    static shader_code shaders[2];
    SceGxmFragmentProgram *programs[2];
    for (int read = SHADER_READ_FLOAT; read <= SHADER_READ_BITS; read++) {
        programs[read] = shader_texture(&shaders[read], read, &error);
        PRINTF(error, "make the program that reads %s", read == SHADER_READ_FLOAT ? "floats" : "bits");
        if (programs[read] == NULL)
            test_exit();
    }
    if (pixels == NULL || created < 0)
        test_exit();
    SceGxmColorSurface surface;
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR,
                                            SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                            SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, WIDTH, HEIGHT, WIDTH, pixels);
    PRINT("initialize the surface", init);

    for (int i = 0; i < FORMATS * 2; i++) {
        const format *f = &formats[i / 2];
        const int is_swizzled = i & 1;
        const char *layout = is_swizzled ? "swizzled" : "linear";
        unsigned char *texels = render_texture_memory(SIZE * SIZE * f->bytes);
        memset(texels, 0, SIZE * SIZE * f->bytes);
        for (int y = 0; y < SIZE; y++) {
            for (int x = 1; x < SIZE; x += 2)
                memcpy(texels + (is_swizzled ? swizzled(x, y) : y * SIZE + x) * f->bytes, f->one, f->bytes);
        }
        SceGxmTexture texture;
        int result = is_swizzled ? sceGxmTextureInitSwizzled(&texture, texels, f->format, SIZE, SIZE, 0)
                                 : sceGxmTextureInitLinear(&texture, texels, f->format, SIZE, SIZE, 0);
        if (result >= 0)
            result = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_LINEAR);
        if (result >= 0)
            result = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_LINEAR);
        PRINTF(result, "%s %s: set up the texture", f->name, layout);
        if (result < 0)
            continue;
        memset(pixels, 0x5A, BLOCK_SIZE);
        const int begin = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
        if (begin >= 0)
            render_textured_rect(programs[f->read], &texture, 0, 0, WIDTH, SIZE, 0, 0, 1, 1);
        const int end = render_end_surface();
        PRINTF(begin < 0 ? begin : end, "%s %s: draw", f->name, layout);
        // From the middle of the second column to the middle of the fourth, away from the edges
        const volatile float *row = pixels + 4 * WIDTH * 2;
        int between = 0;
        for (int x = SCALE + SCALE / 2; x < SCALE * 3 + SCALE / 2; x++)
            between |= row[x * 2] > 0.25f && row[x * 2] < 0.75f;
        const int one = row[(SCALE + SCALE / 2) * 2] > 0.9f, zero = row[(SCALE * 2 + SCALE / 2) * 2] < 0.1f;
        PRINTF(one && zero, "%s %s: the middle of each column has its value", f->name, layout);
        PRINTF(between, "%s %s: pixels with a value between them", f->name, layout);
    }

    for (int i = 0; i < FORMATS; i++) {
        const format *f = &formats[i];
        unsigned char *texels = render_texture_memory((SIZE * SIZE + SIZE * SIZE / 4) * f->bytes);
        memset(texels, 0, SIZE * SIZE * f->bytes);
        for (int j = 0; j < SIZE * SIZE / 4; j++)
            memcpy(texels + (SIZE * SIZE + j) * f->bytes, f->one, f->bytes);
        SceGxmTexture texture;
        int result = sceGxmTextureInitSwizzled(&texture, texels, f->format, SIZE, SIZE, 2);
        if (result >= 0)
            result = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_LINEAR);
        if (result >= 0)
            result = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_LINEAR);
        if (result >= 0)
            result = sceGxmTextureSetMipFilter(&texture, SCE_GXM_TEXTURE_MIP_FILTER_ENABLED);
        PRINTF(result, "%s levels: set up the texture", f->name);
        if (result < 0)
            continue;
        memset(pixels, 0x5A, BLOCK_SIZE);
        const int begin = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
        // 1.23 texels a pixel
        if (begin >= 0)
            render_textured_rect(programs[f->read], &texture, 0, 0, SIZE, SIZE, 0, 0, 1.23f, 1.23f);
        const int end = render_end_surface();
        PRINTF(begin < 0 ? begin : end, "%s levels: draw", f->name);
        int between = 0, first = 0;
        for (int y = 0; y < SIZE; y++) {
            for (int x = 0; x < SIZE; x++) {
                const float value = ((const volatile float *)pixels)[(y * WIDTH + x) * 2];
                between += value > 0.1f && value < 0.9f;
                first += value == 0;
            }
        }
        PRINTF(between == SIZE * SIZE, "%s levels: all pixels have a value between them", f->name);
        PRINTF(first == SIZE * SIZE, "%s levels: all pixels have the first one", f->name);
    }
    test_exit();
    return 0;
}
