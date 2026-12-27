// What a shader gets for each channel of the texture formats that pack three or four floats in 32 bits.
//
// Each texture has 8 by 8 texels with point filters, where all rows have the same 8 texels, and is used once with a
// linear and once with a swizzled layout. It is drawn 1:1 over a linear F16F16F16F16 surface with a shader that reads
// four half floats, and all values fit in half floats. The texels have another value in each channel, so the test
// shows their order.
// It prints red, green and blue of each pixel of a row, and for the format with four channels alpha, as the bits of a
// half float, and whether all rows are the same.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 8
#define TEXELS 4
#define WIDTH 32
#define HEIGHT 32
#define BLOCK_SIZE (64 * 1024)

// Three mantissas, the first one in the lowest bits, with the exponent that they share
#define SHARED(exponent, a, b, c) ((unsigned int)(exponent) << 27 | (c) << 18 | (b) << 9 | (a))
// Floats without a sign and with an exponent of 5 bits, the first one in the lowest bits
#define F11F11F10(a, b, c) ((unsigned int)(c) << 22 | (b) << 11 | (a))
#define F10F10F10(a, b, c, alpha) ((unsigned int)(alpha) << 30 | (c) << 20 | (b) << 10 | (a))

// Different values, small ones, no value in two channels, and large ones
#define SHARED_TEXELS                                                                                                  \
    { SHARED(16, 256, 128, 64), SHARED(8, 300, 200, 100), SHARED(16, 0, 256, 0), SHARED(30, 511, 256, 1) }
#define F11F11F10_TEXELS                                                                                               \
    { F11F11F10(0x3C0, 0x380, 0x1A0), F11F11F10(0x250, 0x210, 0x0F8), F11F11F10(0, 0x3C0, 0),                          \
      F11F11F10(0x7BF, 0x780, 0x020) }
#define F10F10F10_TEXELS                                                                                               \
    { F10F10F10(0x1E0, 0x1C0, 0x1A0, 0), F10F10F10(0x128, 0x108, 0x0F8, 1), F10F10F10(0, 0x1E0, 0, 2),                 \
      F10F10F10(0x3DF, 0x3C0, 0x020, 3) }

static const struct {
    const char *name;
    SceGxmTextureFormat format;
    int channels;
    unsigned int texels[TEXELS];
} formats[] = {
    { "SE5M9M9M9_BGR", SCE_GXM_TEXTURE_FORMAT_SE5M9M9M9_BGR, 3, SHARED_TEXELS },
    { "SE5M9M9M9_RGB", SCE_GXM_TEXTURE_FORMAT_SE5M9M9M9_RGB, 3, SHARED_TEXELS },
    { "F10F11F11_BGR", SCE_GXM_TEXTURE_FORMAT_F10F11F11_BGR, 3, F11F11F10_TEXELS },
    { "U2F10F10F10_ABGR", SCE_GXM_TEXTURE_FORMAT_U2F10F10F10_ABGR, 4, F10F10F10_TEXELS },
    { "U2F10F10F10_ARGB", SCE_GXM_TEXTURE_FORMAT_U2F10F10F10_ARGB, 4, F10F10F10_TEXELS },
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
    volatile unsigned short *pixels
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the surface memory", error);
    SceGxmRenderTarget *target;
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    SceGxmFragmentProgram *program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("make the program", error);
    if (pixels == NULL || created < 0 || program == NULL)
        test_exit();
    SceGxmColorSurface surface;
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR,
                                            SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                            SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, WIDTH, HEIGHT, WIDTH, (void *)pixels);
    PRINT("initialize the surface", init);

    for (int i = 0; i < FORMATS * 2; i++) {
        const int format = i / 2, is_swizzled = i & 1;
        const char *name = formats[format].name, *layout = is_swizzled ? "swizzled" : "linear";
        unsigned int *texels = render_texture_memory(SIZE * SIZE * sizeof(*texels));
        for (int y = 0; y < SIZE; y++) {
            for (int x = 0; x < SIZE; x++)
                texels[is_swizzled ? swizzled(x, y) : y * SIZE + x] = formats[format].texels[x % TEXELS];
        }
        SceGxmTexture texture;
        const int result = is_swizzled
            ? sceGxmTextureInitSwizzled(&texture, texels, formats[format].format, SIZE, SIZE, 0)
            : sceGxmTextureInitLinear(&texture, texels, formats[format].format, SIZE, SIZE, 0);
        PRINTF(result, "%s %s: set up the texture", name, layout);
        if (result < 0)
            continue;
        for (int j = 0; j < BLOCK_SIZE / 2; j++)
            pixels[j] = 0x5A5A;
        const int begin = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
        if (begin >= 0)
            render_textured_rect(program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
        const int end = render_end_surface();
        PRINTF(begin < 0 ? begin : end, "%s %s: draw", name, layout);
        static const char *const channels[] = { "red", "green", "blue", "alpha" };
        for (int x = 0; x < TEXELS; x++) {
            for (int channel = 0; channel < formats[format].channels; channel++)
                PRINTF(pixels[x * 4 + channel], "%s %s: %s of pixel %d", name, layout, channels[channel], x);
        }
        int same = 1;
        for (int y = 0; y < SIZE; y++) {
            for (int x = 0; x < SIZE; x++) {
                for (int channel = 0; channel < formats[format].channels; channel++)
                    same &= pixels[(y * WIDTH + x) * 4 + channel] == pixels[x % TEXELS * 4 + channel];
            }
        }
        PRINTF(same, "%s %s: all rows are the same", name, layout);
    }
    test_exit();
    return 0;
}
