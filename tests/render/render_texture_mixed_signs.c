// What a shader gets from textures with both signed and unsigned components. U6S5S5 and S5S5U6 have a red and a green
// of 5 bits from -1 to 1 and a blue of 6 bits from 0 to 1. X8S8S8U8 and X8U8S8S8 have 8 bits that aren't used, and one
// of their other components is unsigned.
//
// Each texture has 32 by 1 texels with point filters and is drawn over 32 by 1 pixels of a linear F16F16F16F16 surface
// with a shader that reads half floats. The two components of 5 bits go through all of their values in opposite
// directions.
// A line has the components of four texels, red first, in ten thousandths.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "test.h"

#define TEXELS 32
#define WIDTH 32
#define HEIGHT 32
#define BLOCK_SIZE (64 * 1024)

static char line[512];
static int length;

#define ADD(...) length += sceClibSnprintf(line + length, sizeof(line) - length, __VA_ARGS__)

static void end_line(void) {
    ADD("\n");
    test_output(line, length);
    length = 0;
}

// The number that the bits of a half float stand for, in ten thousandths
static int get_number(unsigned int half) {
    const unsigned int exponent = half >> 10 & 31;
    const float fraction = (half & 0x3FF) / 1024.0f;
    const float value = exponent == 0 ? fraction * 0x1p-14f : (1 + fraction) * (1u << exponent) * 0x1p-15f;
    const int number = (int)(value * 10000.0f + 0.5f);
    return half & 0x8000 ? -number : number;
}

static unsigned int get_field(unsigned int value, int bits, int shift) {
    return (value & ((1u << bits) - 1)) << shift;
}

// Each component goes through its values with another start and another step
static unsigned int make_texel(SceGxmTextureFormat format, unsigned int i) {
    // Zero, the values next to it, both ends and some in between
    static const unsigned char bytes[] = { 0, 1, 0x33, 0x40, 0x7E, 0x7F, 0x80, 0x81, 0x82, 0xC0, 0xCD, 0xFE, 0xFF };
    const unsigned int low = bytes[i % sizeof(bytes)];
    const unsigned int middle = bytes[(i * 2 + 5) % sizeof(bytes)];
    const unsigned int high = bytes[(i * 5 + 3) % sizeof(bytes)];
    switch (format) {
    case SCE_GXM_TEXTURE_FORMAT_U6S5S5_BGR:
        return get_field(i, 5, 0) | get_field(31 - i, 5, 5) | get_field(i * 2 + i % 2, 6, 10);
    case SCE_GXM_TEXTURE_FORMAT_S5S5U6_RGB:
        return get_field(i * 2 + i % 2, 6, 0) | get_field(31 - i, 5, 6) | get_field(i, 5, 11);
    default:
        return low | middle << 8 | high << 16 | 0x5Au << 24;
    }
}

static void run_format(SceGxmFragmentProgram *program, SceGxmRenderTarget *target, const SceGxmColorSurface *surface,
                       volatile unsigned short *pixels, const char *name, SceGxmTextureFormat format, int bytes) {
    unsigned char *data = render_texture_memory(TEXELS * bytes);
    for (unsigned int i = 0; i < TEXELS; i++) {
        const unsigned int texel = make_texel(format, i);
        memcpy(data + i * bytes, &texel, bytes);
    }
    // An alpha of 0 is a pixel that wasn't drawn
    for (int i = 0; i < TEXELS * 4; i++)
        pixels[i] = 0;
    SceGxmTexture texture;
    int result = sceGxmTextureInitLinear(&texture, data, format, TEXELS, 1, 0);
    if (result >= 0)
        result = render_begin_surface(target, NULL, surface, NULL, WIDTH, HEIGHT);
    if (result >= 0) {
        render_textured_rect(program, &texture, 0, 0, TEXELS, 1, 0, 0, 1, 1);
        result = render_end_surface();
    }
    PRINT(name, result);
    for (unsigned int x = 0; result >= 0 && x < TEXELS; x++) {
        if (x % 4 == 0)
            ADD("  %d to %d:", x, x + 3);
        for (int channel = 0; channel < 4; channel++)
            ADD(" %d", get_number(pixels[x * 4 + channel]));
        if (x % 4 != 3)
            ADD(",");
        else
            end_line();
    }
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
    SceGxmFragmentProgram *program =
        render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("make the program", error);
    if (pixels == NULL || created < 0 || program == NULL)
        test_exit();
    SceGxmColorSurface surface;
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR,
                                            SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                            SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, WIDTH, HEIGHT, WIDTH, pixels);
    PRINT("initialize the surface", init);

    run_format(program, target, &surface, pixels, "U6S5S5_BGR", SCE_GXM_TEXTURE_FORMAT_U6S5S5_BGR, 2);
    run_format(program, target, &surface, pixels, "S5S5U6_RGB", SCE_GXM_TEXTURE_FORMAT_S5S5U6_RGB, 2);
    run_format(program, target, &surface, pixels, "X8S8S8U8_1BGR", SCE_GXM_TEXTURE_FORMAT_X8S8S8U8_1BGR, 4);
    run_format(program, target, &surface, pixels, "X8U8S8S8_1RGB", SCE_GXM_TEXTURE_FORMAT_X8U8S8S8_1RGB, 4);
    test_exit();
    return 0;
}
