// What a shader gets from textures of integers when their results aren't normalized: with
// SCE_GXM_TEXTURE_NORMALIZE_DISABLED the components are the integers themselves, such as 0 to 255, instead of 0 to 1.
//
// Each texture has 8 by 1 texels with point filters and is drawn over 8 by 1 pixels of a linear F16F16F16F16 surface.
// One shader reads 32 bit floats, and the surface gets the first two components of each read as they are. The other
// one reads half floats, and the surface gets all four components. Formats with components of more than 8 bits are only
// read as 32 bit floats.
// The mode has no effect on formats of floats, on U2U10U10U10 and on textures with gamma. They are here to show it.
// render_texture_lowest_values has the lowest values of the signed formats.
//
// The P8 texture has the first 8 colors of its palette. The textures of blocks, those with 8 bytes, have the same block
// twice, and their texels are by turns its first and its second color.
// A line has the components of each texel, red first. The numbers are rounded to hundredths.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "shader_code.h"
#include "test.h"

#define TEXELS 8
#define WIDTH 32
#define HEIGHT 32
#define BLOCK_SIZE (64 * 1024)

// vitasdk has a stub for it but no prototype
int sceGxmTextureSetNormalizeMode(SceGxmTexture *texture, SceGxmTextureNormalizeMode mode);

enum { FLOATS = 1, HALVES = 2 };

static const struct format {
    const char *name;
    SceGxmTextureFormat format;
    unsigned int gamma;
    int bytes, channels, reads;
    unsigned int texels[TEXELS];
} formats[] = {
    { "U8", SCE_GXM_TEXTURE_FORMAT_U8_RRRR, 0, 1, 1, FLOATS | HALVES, { 0, 1, 2, 51, 127, 128, 254, 255 } },
    { "U8 with 1 for the rest", SCE_GXM_TEXTURE_FORMAT_U8_R111, 0, 1, 4, HALVES, { 0, 1, 2, 51, 127, 128, 254, 255 } },
    { "S8", SCE_GXM_TEXTURE_FORMAT_S8_RRRR, 0, 1, 1, FLOATS | HALVES, { 0, 1, 51, 127, 0xFF, 0xCD, 0x81, 0xC0 } },
    { "S8 with 1 for alpha", SCE_GXM_TEXTURE_FORMAT_S8_1RRR, 0, 1, 4, HALVES,
      { 0, 1, 51, 127, 0xFF, 0xCD, 0x81, 0xC0 } },
    { "U8U8", SCE_GXM_TEXTURE_FORMAT_U8U8_GRGR, 0, 2, 2, FLOATS | HALVES,
      { 0, 0x0001, 0x0100, 0x3380, 0x8033, 0xFF00, 0x00FF, 0xFFFF } },
    { "S8S8", SCE_GXM_TEXTURE_FORMAT_S8S8_GRGR, 0, 2, 2, FLOATS | HALVES,
      { 0, 0x0001, 0x0100, 0x33C0, 0xC033, 0xFF00, 0x00FF, 0x817F } },
    { "U8U8U8", SCE_GXM_TEXTURE_FORMAT_U8U8U8_BGR, 0, 3, 4, FLOATS | HALVES,
      { 0, 0x000001, 0x030201, 0x604020, 0xFF0000, 0x00FF00, 0x3300FF, 0xFFFFFF } },
    { "S8S8S8", SCE_GXM_TEXTURE_FORMAT_S8S8S8_BGR, 0, 3, 4, FLOATS | HALVES,
      { 0, 0x000001, 0x030201, 0x604020, 0xFF0000, 0x008100, 0x3300CD, 0x7F7F7F } },
    { "U8U8U8U8", SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 0, 4, 4, FLOATS | HALVES,
      { 0, 0x00000001, 0x04030201, 0x80604020, 0xFF000000, 0x00FF0000, 0x3300FF00, 0xFFFFFFFF } },
    { "U8U8U8U8 with 1 for alpha", SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1BGR, 0, 4, 4, HALVES,
      { 0, 0x00000001, 0x04030201, 0x80604020, 0xFF000000, 0x00FF0000, 0x3300FF00, 0xFFFFFFFF } },
    { "S8S8S8S8", SCE_GXM_TEXTURE_FORMAT_S8S8S8S8_ABGR, 0, 4, 4, FLOATS | HALVES,
      { 0, 0x00000001, 0x04030201, 0x7F402010, 0xFF000000, 0x00FF0000, 0xCD00FF00, 0x81818181 } },
    { "U8U3U3U2", SCE_GXM_TEXTURE_FORMAT_U8U3U3U2_ARGB, 0, 2, 4, FLOATS | HALVES,
      { 0, 0x0001, 0x0004, 0x0020, 0x0100, 0x336D, 0xFF00, 0xFFFF } },
    { "U4U4U4U4", SCE_GXM_TEXTURE_FORMAT_U4U4U4U4_ABGR, 0, 2, 4, FLOATS | HALVES,
      { 0, 0x0001, 0x4321, 0x8765, 0xF000, 0x0F00, 0x30F0, 0xFFFF } },
    { "U5U6U5", SCE_GXM_TEXTURE_FORMAT_U5U6U5_BGR, 0, 2, 3, FLOATS | HALVES,
      { 0, 0x0001, 0x0020, 0x0800, 0x8410, 0xF800, 0x07E0, 0xFFFF } },
    { "U1U5U5U5", SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ABGR, 0, 2, 4, FLOATS | HALVES,
      { 0, 0x0001, 0x0020, 0x0400, 0x8000, 0x4210, 0x7C00, 0xFFFF } },
    { "U16", SCE_GXM_TEXTURE_FORMAT_U16_RRRR, 0, 2, 1, FLOATS,
      { 0, 1, 255, 256, 0x1000, 0x8000, 0xC000, 0xFF00 } },
    { "S16", SCE_GXM_TEXTURE_FORMAT_S16_RRRR, 0, 2, 1, FLOATS,
      { 0, 1, 255, 256, 0x7F00, 0xFFFF, 0xFF00, 0xC000 } },
    { "U16U16", SCE_GXM_TEXTURE_FORMAT_U16U16_GRGR, 0, 4, 2, FLOATS,
      { 0, 1, 0x00010000, 0x01000080, 0x80004000, 0xFF000000, 0x0000FF00, 0xC000C000 } },
    { "S16S16", SCE_GXM_TEXTURE_FORMAT_S16S16_GRGR, 0, 4, 2, FLOATS,
      { 0, 1, 0x00010000, 0x01000080, 0xC0004000, 0xFF000000, 0x0000FF00, 0x7F007F00 } },
    { "X8U24", SCE_GXM_TEXTURE_FORMAT_X8U24_SD, 0, 4, 1, FLOATS,
      { 0, 1, 256, 0x10000, 0x400000, 0x800000, 0xC00000, 0xFF0000 } },
    { "U2U10U10U10", SCE_GXM_TEXTURE_FORMAT_U2U10U10U10_ABGR, 0, 4, 4, FLOATS,
      { 0, 0x000003FF, 0x000FFC00, 0x3FF00000, 0xC0000000, 0x15555555, 0x2AAAAAAA, 0xFFFFFFFF } },
    { "F16", SCE_GXM_TEXTURE_FORMAT_F16_RRRR, 0, 2, 1, FLOATS | HALVES,
      { 0, 0x3400, 0x3800, 0x3C00, 0x4000, 0xBC00, 0x5640, 0x5BF8 } },
    { "P8", SCE_GXM_TEXTURE_FORMAT_P8_ABGR, 0, 1, 4, FLOATS | HALVES, { 0, 1, 2, 3, 4, 5, 6, 7 } },
    { "UBC1", SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR, 0, 8, 4, FLOATS | HALVES, { 0x07E0F81F, 0x44444444 } },
    { "UBC4", SCE_GXM_TEXTURE_FORMAT_UBC4_RRRR, 0, 8, 1, FLOATS | HALVES, { 0x820832C8, 0x20820820 } },
    { "UBC4 with 1 for alpha", SCE_GXM_TEXTURE_FORMAT_UBC4_1RRR, 0, 8, 4, HALVES, { 0x820832C8, 0x20820820 } },
    { "SBC4", SCE_GXM_TEXTURE_FORMAT_SBC4_RRRR, 0, 8, 1, FLOATS | HALVES, { 0x8208CE64, 0x20820820 } },
    { "SBC4 with 1 for alpha", SCE_GXM_TEXTURE_FORMAT_SBC4_1RRR, 0, 8, 4, HALVES, { 0x8208CE64, 0x20820820 } },
    { "U8U8U8U8 with gamma", SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SCE_GXM_TEXTURE_GAMMA_BGR, 4, 4, FLOATS | HALVES,
      { 0, 0x000000FF, 0x0000FF00, 0x00FF0000, 0xFF000000, 0x33000000, 0x80FFFFFF, 0xFFFFFFFF } },
};

static char line[512];
static int length;
static unsigned int *palette;

#define ADD(...) length += sceClibSnprintf(line + length, sizeof(line) - length, __VA_ARGS__)

static void add_number(float value) {
    const float scaled = value * 100.0f;
    const int hundredths = (int)(scaled < 0 ? scaled - 0.5f : scaled + 0.5f);
    const int size = hundredths < 0 ? -hundredths : hundredths;
    ADD(" %s%d", hundredths < 0 ? "-" : "", size / 100);
    if (size % 100 != 0)
        ADD(".%02d", size % 100);
}

// The number that the bits of a half float stand for
static float half_value(unsigned int half) {
    const unsigned int exponent = half >> 10 & 31;
    const float fraction = (half & 0x3FF) / 1024.0f;
    const float value = exponent == 0 ? fraction * 0x1p-14f : (1 + fraction) * (1u << exponent) * 0x1p-15f;
    return half & 0x8000 ? -value : value;
}

static void run_format(SceGxmFragmentProgram *program, SceGxmRenderTarget *target, const SceGxmColorSurface *surface,
                       void *pixels, const struct format *format, int read) {
    unsigned char *data = render_texture_memory(TEXELS * format->bytes);
    if (data == NULL) {
        ADD("%s: no memory for the texture\n", format->name);
        test_output(line, length);
        test_exit();
    }
    const int has_blocks = format->bytes == 8;
    for (int i = 0; i < TEXELS; i++)
        memcpy(data + i * format->bytes, &format->texels[has_blocks ? 0 : i], format->bytes);
    // No texel gives this, 12864324 as a float and 14.53 as a half
    for (int i = 0; i < TEXELS * 2; i++)
        ((volatile unsigned int *)pixels)[i] = 0x4B444B44;
    SceGxmTexture texture;
    int result = has_blocks ? sceGxmTextureInitSwizzled(&texture, data, format->format, TEXELS, 4, 0)
                            : sceGxmTextureInitLinear(&texture, data, format->format, TEXELS, 1, 0);
    if (result >= 0 && format->format == SCE_GXM_TEXTURE_FORMAT_P8_ABGR)
        result = sceGxmTextureSetPalette(&texture, palette);
    if (result >= 0 && format->gamma != 0)
        result = sceGxmTextureSetGammaMode(&texture, format->gamma);
    if (result >= 0)
        result = sceGxmTextureSetNormalizeMode(&texture, SCE_GXM_TEXTURE_NORMALIZE_DISABLED);
    if (result >= 0)
        result = render_begin_surface(target, NULL, surface, NULL, WIDTH, HEIGHT);
    if (result >= 0) {
        render_textured_rect(program, &texture, 0, 0, TEXELS, 1, 0, 0, 1, 1);
        result = render_end_surface();
    }
    ADD("%s, %s:", format->name, read == FLOATS ? "floats" : "halves");
    if (result < 0)
        ADD(" error 0x%08X", (unsigned int)result);
    const int channels = read == FLOATS && format->channels > 2 ? 2 : format->channels;
    for (int x = 0; result >= 0 && x < TEXELS; x++) {
        for (int channel = 0; channel < channels; channel++) {
            if (read == FLOATS)
                add_number(((const volatile float *)pixels)[x * 2 + channel]);
            else
                add_number(half_value(((const volatile unsigned short *)pixels)[x * 4 + channel]));
        }
        if (x != TEXELS - 1)
            ADD(",");
    }
    ADD("\n");
    test_output(line, length);
    length = 0;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    void *pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the surface memory", error);
    SceGxmRenderTarget *target;
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    static shader_code shader;
    SceGxmFragmentProgram *floats = shader_texture(&shader, SHADER_READ_FLOAT, &error);
    PRINT("make the program that reads floats", error);
    SceGxmFragmentProgram *halves =
        render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("make the program that reads halves", error);
    palette = render_texture_memory(256 * sizeof(palette[0]));
    PRINT("allocate the palette", palette == NULL ? -1 : 0);
    if (pixels == NULL || created < 0 || floats == NULL || halves == NULL || palette == NULL)
        test_exit();
    // Color 1 is 9, 18, 27, 36
    for (int i = 0; i < 256; i++)
        palette[i] = 0x04030201u * (i % TEXELS * 8 + 1);
    SceGxmColorSurface surface;
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR,
                                            SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                            SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, WIDTH, HEIGHT, WIDTH, pixels);
    PRINT("initialize the surface", init);

    for (unsigned int i = 0; i < sizeof(formats) / sizeof(formats[0]); i++) {
        if (formats[i].reads & FLOATS)
            run_format(floats, target, &surface, pixels, &formats[i], FLOATS);
        if (formats[i].reads & HALVES)
            run_format(halves, target, &surface, pixels, &formats[i], HALVES);
    }
    test_exit();
    return 0;
}
