// What a shader gets from textures with gamma. Their red, green and blue are places on the curve of sRGB, and the
// shader reads the linear numbers that belong to them. Alpha is always linear. For textures with one or two components
// the gamma mode says which of them are on the curve.
//
// Each texture is drawn over a few pixels of a linear F16F16F16F16 surface with a shader that reads half floats. The
// test puts each number back on the curve and rounds it to 8 bits. So a component on the curve is printed as the
// texture holds it, and a linear one gets larger (0x80 becomes 0xBC).
// - "U8 values": how many of the 256 values of an U8 texture come back
// - The lines of the formats have the components of 8 texels, red.green.blue.alpha. Components of less than 8 bits are
//   widened to 8 bits first, by repeating their high bits.
// - P8 and P4 have the 8 texels of U8U8U8U8 in their palettes
// - The lines of the block formats have the first 4 texels. The colors of an UBC block are mixed first and then read
//   from the curve. All texels of the PVRT blocks have the same color.
// - "linear filter": the pixel is in the middle between two texels and gets the average of their linear numbers
#include <math.h>
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "test.h"

#define TEXELS 8
#define WIDTH 256
#define HEIGHT 32
#define BLOCK_SIZE (256 * 1024)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
// The largest half float, for pixels that weren't drawn
#define UNTOUCHED 0x7BFF

#define COLORS_8888 \
    { 0, 0x80804020, 0x40204080, 0xBC0000BC, 0x00BCBC00, 0x0A0A0A0A, 0xC0804001, 0xFFFFFFFF }
#define COLORS_88 \
    { 0, 0x8040, 0x4080, 0xBC00, 0x00BC, 0x0A0A, 0x8001, 0xFFFF }

static const struct {
    const char *name;
    SceGxmTextureFormat format;
    unsigned int gamma;
    int bytes;
    unsigned int texels[TEXELS];
} formats[] = {
    { "U8_111R", SCE_GXM_TEXTURE_FORMAT_U8_111R, SCE_GXM_TEXTURE_GAMMA_R, 1, { 0, 1, 10, 64, 128, 188, 254, 255 } },
    { "U8_R111", SCE_GXM_TEXTURE_FORMAT_U8_R111, SCE_GXM_TEXTURE_GAMMA_R, 1, { 0, 1, 10, 64, 128, 188, 254, 255 } },
    { "U8U8_GRGR", SCE_GXM_TEXTURE_FORMAT_U8U8_GRGR, SCE_GXM_TEXTURE_GAMMA_GR, 2, COLORS_88 },
    { "U8U8_GRRR", SCE_GXM_TEXTURE_FORMAT_U8U8_GRRR, SCE_GXM_TEXTURE_GAMMA_GR, 2, COLORS_88 },
    { "U8U8_GRGR, only red", SCE_GXM_TEXTURE_FORMAT_U8U8_GRGR, SCE_GXM_TEXTURE_GAMMA_R, 2, COLORS_88 },
    { "U8U8_GRRR, only red", SCE_GXM_TEXTURE_FORMAT_U8U8_GRRR, SCE_GXM_TEXTURE_GAMMA_R, 2, COLORS_88 },
    { "U8U8_RGGG, only red", SCE_GXM_TEXTURE_FORMAT_U8U8_RGGG, SCE_GXM_TEXTURE_GAMMA_R, 2, COLORS_88 },
    { "U8U8U8U8_ABGR", SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SCE_GXM_TEXTURE_GAMMA_BGR, 4, COLORS_8888 },
    { "U8U8U8U8_ARGB", SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ARGB, SCE_GXM_TEXTURE_GAMMA_BGR, 4, COLORS_8888 },
    { "U8U8U8U8_RGBA", SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_RGBA, SCE_GXM_TEXTURE_GAMMA_BGR, 4, COLORS_8888 },
    { "U8U8U8U8_BGRA", SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_BGRA, SCE_GXM_TEXTURE_GAMMA_BGR, 4, COLORS_8888 },
    { "X8U8U8U8_1BGR", SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1BGR, SCE_GXM_TEXTURE_GAMMA_BGR, 4, COLORS_8888 },
    { "U8U8U8X8_RGB1", SCE_GXM_TEXTURE_FORMAT_U8U8U8X8_RGB1, SCE_GXM_TEXTURE_GAMMA_BGR, 4, COLORS_8888 },
    { "U8U8U8_BGR", SCE_GXM_TEXTURE_FORMAT_U8U8U8_BGR, SCE_GXM_TEXTURE_GAMMA_BGR, 3, COLORS_8888 },
    { "U8U8U8_RGB", SCE_GXM_TEXTURE_FORMAT_U8U8U8_RGB, SCE_GXM_TEXTURE_GAMMA_BGR, 3, COLORS_8888 },
    { "U4U4U4U4_ABGR", SCE_GXM_TEXTURE_FORMAT_U4U4U4U4_ABGR, SCE_GXM_TEXTURE_GAMMA_BGR, 2,
      { 0, 0x1111, 0x8765, 0x5678, 0xF00F, 0x0FF0, 0xACDE, 0xFFFF } },
    { "U4U4U4U4_RGBA", SCE_GXM_TEXTURE_FORMAT_U4U4U4U4_RGBA, SCE_GXM_TEXTURE_GAMMA_BGR, 2,
      { 0, 0x1111, 0x8765, 0x5678, 0xF00F, 0x0FF0, 0xACDE, 0xFFFF } },
    { "U8U3U3U2_ARGB", SCE_GXM_TEXTURE_FORMAT_U8U3U3U2_ARGB, SCE_GXM_TEXTURE_GAMMA_BGR, 2,
      { 0, 0x8025, 0x404A, 0xBC6F, 0x0092, 0x0AB5, 0xC0DA, 0xFFFF } },
    { "U1U5U5U5_ABGR", SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ABGR, SCE_GXM_TEXTURE_GAMMA_BGR, 2,
      { 0, 0x0421, 0x8443, 0x4210, 0xC631, 0x7C1F, 0x83E0, 0xFFFF } },
    { "U5U5U5U1_RGBA", SCE_GXM_TEXTURE_FORMAT_U5U5U5U1_RGBA, SCE_GXM_TEXTURE_GAMMA_BGR, 2,
      { 0, 0x0842, 0x8443, 0x4210, 0xC631, 0x7C1F, 0x83E0, 0xFFFF } },
    { "U5U6U5_BGR", SCE_GXM_TEXTURE_FORMAT_U5U6U5_BGR, SCE_GXM_TEXTURE_GAMMA_BGR, 2,
      { 0, 0x0821, 0x1062, 0x8410, 0xC631, 0xF81F, 0x07E0, 0xFFFF } },
    { "U5U6U5_RGB", SCE_GXM_TEXTURE_FORMAT_U5U6U5_RGB, SCE_GXM_TEXTURE_GAMMA_BGR, 2,
      { 0, 0x0821, 0x1062, 0x8410, 0xC631, 0xF81F, 0x07E0, 0xFFFF } },
};

// The first four texels of each row in an UBC block have the four values of a color or alpha that these bits stand for
#define COLORS_0123 0xE4E4E4E4
#define COLORS_0101 0x44444444
// The values 0, 1, 6 and 7. The last two are 0 and 255 when the first one of the block is the smaller one.
#define ALPHAS_0167(first, second) 0x8F880000 | (second) << 8 | (first), 0xF88F88F8

static const struct {
    const char *name;
    SceGxmTextureFormat format;
    unsigned int gamma;
    int width, words;
    unsigned int block[4];
} block_formats[] = {
    // White and black, and the two colors between them
    { "UBC1_ABGR", SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR, SCE_GXM_TEXTURE_GAMMA_BGR, 4, 2, { 0x0000FFFF, COLORS_0123 } },
    // Alpha 0, 5, 10 and 15 of 15
    { "UBC2_ABGR", SCE_GXM_TEXTURE_FORMAT_UBC2_ABGR, SCE_GXM_TEXTURE_GAMMA_BGR, 4, 4,
      { 0xFA50FA50, 0xFA50FA50, 0x07F0F810, COLORS_0101 } },
    { "UBC3_ABGR", SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR, SCE_GXM_TEXTURE_GAMMA_BGR, 4, 4,
      { ALPHAS_0167(0x40, 0xC0), 0x07F0F810, COLORS_0101 } },
    { "UBC4_111R", SCE_GXM_TEXTURE_FORMAT_UBC4_111R, SCE_GXM_TEXTURE_GAMMA_R, 4, 2, { ALPHAS_0167(0x40, 0xC0) } },
    { "UBC5_GRGR", SCE_GXM_TEXTURE_FORMAT_UBC5_GRGR, SCE_GXM_TEXTURE_GAMMA_GR, 4, 4,
      { ALPHAS_0167(0x40, 0xC0), ALPHAS_0167(0x20, 0x80) } },
    { "UBC5_GRGR, only red", SCE_GXM_TEXTURE_FORMAT_UBC5_GRGR, SCE_GXM_TEXTURE_GAMMA_R, 4, 4,
      { ALPHAS_0167(0x40, 0xC0), ALPHAS_0167(0x20, 0x80) } },
    // The second color of a block has 31, 16 and 8 of 31 without alpha, or 15, 4 and 8 of 15 with an alpha
    { "PVRT4BPP_ABGR", SCE_GXM_TEXTURE_FORMAT_PVRT4BPP_ABGR, SCE_GXM_TEXTURE_GAMMA_BGR, 8, 2, { ~0u, 0xFE080000 } },
    { "PVRT4BPP_ABGR, alpha", SCE_GXM_TEXTURE_FORMAT_PVRT4BPP_ABGR, SCE_GXM_TEXTURE_GAMMA_BGR, 8, 2,
      { ~0u, 0x4F480000 } },
    { "PVRT2BPP_ABGR", SCE_GXM_TEXTURE_FORMAT_PVRT2BPP_ABGR, SCE_GXM_TEXTURE_GAMMA_BGR, 16, 2, { ~0u, 0xFE080000 } },
    { "PVRTII4BPP_ABGR", SCE_GXM_TEXTURE_FORMAT_PVRTII4BPP_ABGR, SCE_GXM_TEXTURE_GAMMA_BGR, 8, 2, { ~0u, 0xFE080000 } },
    { "PVRTII2BPP_ABGR", SCE_GXM_TEXTURE_FORMAT_PVRTII2BPP_ABGR, SCE_GXM_TEXTURE_GAMMA_BGR, 16, 2,
      { ~0u, 0xFE080000 } },
};

static SceGxmRenderTarget *target;
static SceGxmColorSurface surface;
static SceGxmFragmentProgram *program;
static volatile unsigned short *pixels;

// The place of a linear number on the curve, in 8 bits. A negative one gets a third digit, as no texel is negative.
static unsigned int get_curve_value(unsigned int half) {
    const unsigned int exponent = half >> 10 & 31;
    const float fraction = (half & 0x3FF) / 1024.0f;
    const float number = exponent == 0 ? fraction * 0x1p-14f : (1 + fraction) * (1u << exponent) * 0x1p-15f;
    const float place = number <= 0.0031308f ? number * 12.92f : 1.055f * powf(number, 1 / 2.4f) - 0.055f;
    return (half > 0x8000 ? 0x100 : 0) + (unsigned int)(place * 255.0f + 0.5f);
}

static void *allocate(unsigned int size) {
    void *memory = render_texture_memory(size);
    if (memory == NULL) {
        PRINT("allocate the texture memory", -1);
        test_exit();
    }
    return memory;
}

// Draws the start of a texture over the first count pixels
static int draw(SceGxmTexture *texture, unsigned int gamma, SceGxmTextureFilter filter, int count, float u, float v) {
    for (int i = 0; i < count * 4; i++)
        pixels[i] = UNTOUCHED;
    int error = sceGxmTextureSetGammaMode(texture, gamma);
    if (error >= 0)
        error = sceGxmTextureSetMinFilter(texture, filter);
    if (error >= 0)
        error = sceGxmTextureSetMagFilter(texture, filter);
    if (error >= 0)
        error = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
    if (error < 0)
        return error;
    render_textured_rect(program, texture, 0, 0, count, 1, 0, 0, u, v);
    return render_end_surface();
}

static void print_texels(const char *name, int error, int count) {
    if (error < 0) {
        PRINT(name, error);
        return;
    }
    char line[256];
    int length = sceClibSnprintf(line, sizeof(line), "%s:", name);
    for (int x = 0; x < count; x++)
        length += sceClibSnprintf(line + length, sizeof(line) - length, " %02X.%02X.%02X.%02X",
                                  get_curve_value(pixels[x * 4]), get_curve_value(pixels[x * 4 + 1]),
                                  get_curve_value(pixels[x * 4 + 2]), get_curve_value(pixels[x * 4 + 3]));
    length += sceClibSnprintf(line + length, sizeof(line) - length, "\n");
    test_output(line, length);
}

static void test_values(void) {
    unsigned char *data = allocate(256);
    SceGxmTexture texture;
    for (int i = 0; i < 256; i++)
        data[i] = i;
    int error = sceGxmTextureInitLinear(&texture, data, SCE_GXM_TEXTURE_FORMAT_U8_RRRR, 256, 1, 0);
    if (error >= 0)
        error = draw(&texture, SCE_GXM_TEXTURE_GAMMA_R, SCE_GXM_TEXTURE_FILTER_POINT, 256, 1, 1);
    int same = 0;
    for (int i = 0; error >= 0 && i < 256 * 4; i++)
        same += get_curve_value(pixels[i]) == (unsigned int)i / 4;
    PRINT("U8 values", error < 0 ? error : same / 4);
}

static void test_format(int index) {
    const int bytes = formats[index].bytes;
    unsigned char *data = allocate(TEXELS * bytes);
    SceGxmTexture texture;
    for (int i = 0; i < TEXELS; i++)
        memcpy(data + i * bytes, &formats[index].texels[i], bytes);
    int error = sceGxmTextureInitLinear(&texture, data, formats[index].format, TEXELS, 1, 0);
    if (error >= 0)
        error = draw(&texture, formats[index].gamma, SCE_GXM_TEXTURE_FILTER_POINT, TEXELS, 1, 1);
    print_texels(formats[index].name, error, TEXELS);
}

// The entries of the palette repeat the 8 colors, and each texel uses another one of them
static void test_palette(const char *name, SceGxmTextureFormat format, int bits) {
    static const unsigned int colors[TEXELS] = COLORS_8888;
    unsigned char *data = allocate(TEXELS);
    unsigned int *palette = allocate(sizeof(palette[0]) << bits);
    SceGxmTexture texture;
    memset(data, 0, TEXELS);
    for (int i = 0; i < TEXELS; i++)
        data[i * bits / 8] |= (bits == 8 ? i * 33 : i * 9 % 16) << i * bits % 8;
    for (int i = 0; i < 1 << bits; i++)
        palette[i] = colors[i % TEXELS];
    int error = sceGxmTextureInitLinear(&texture, data, format, TEXELS, 1, 0);
    if (error >= 0)
        error = sceGxmTextureSetPalette(&texture, palette);
    if (error >= 0)
        error = draw(&texture, SCE_GXM_TEXTURE_GAMMA_BGR, SCE_GXM_TEXTURE_FILTER_POINT, TEXELS, 1, 1);
    print_texels(name, error, TEXELS);
}

static void test_blocks(int index) {
    const int words = block_formats[index].words, width = block_formats[index].width;
    // UBC textures have one block, PVRT textures four
    const int height = width == 4 ? 4 : 8, blocks = width == 4 ? 1 : 4;
    unsigned int *data = allocate(blocks * words * 4);
    SceGxmTexture texture;
    for (int i = 0; i < blocks * words; i++)
        data[i] = block_formats[index].block[i % words];
    int error = sceGxmTextureInitSwizzled(&texture, data, block_formats[index].format, width, height, 0);
    if (error >= 0)
        error = draw(&texture, block_formats[index].gamma, SCE_GXM_TEXTURE_FILTER_POINT, 4, 4.0f / width,
                     1.0f / height);
    print_texels(block_formats[index].name, error, 4);
}

static void test_filter(void) {
    unsigned int *data = allocate(8);
    SceGxmTexture texture;
    data[0] = 0x40400020;
    data[1] = 0xC0FF90E0;
    int error = sceGxmTextureInitLinear(&texture, data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 2, 1, 0);
    if (error >= 0)
        error = draw(&texture, SCE_GXM_TEXTURE_GAMMA_BGR, SCE_GXM_TEXTURE_FILTER_LINEAR, 1, 1, 1);
    print_texels("linear filter", error, 1);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the surface memory", error);
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("make the program", error);
    if (pixels == NULL || created < 0 || program == NULL)
        test_exit();
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR,
                                            SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                            SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, WIDTH, HEIGHT, WIDTH, (void *)pixels);
    PRINT("initialize the surface", init);

    test_values();
    for (unsigned int i = 0; i < COUNT(formats); i++)
        test_format(i);
    test_palette("P8_ABGR", SCE_GXM_TEXTURE_FORMAT_P8_ABGR, 8);
    test_palette("P8_RGBA", SCE_GXM_TEXTURE_FORMAT_P8_RGBA, 8);
    test_palette("P4_ABGR", SCE_GXM_TEXTURE_FORMAT_P4_ABGR, 4);
    for (unsigned int i = 0; i < COUNT(block_formats); i++)
        test_blocks(i);
    test_filter();
    test_exit();
    return 0;
}
