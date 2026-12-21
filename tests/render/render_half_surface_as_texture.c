// What a texture of another format reads from the memory of an F16F16F16F16 color surface the GPU drew:
// the surface is cleared to known halves, then textures of 8 and 16 bit formats, signed and unsigned,
// over the same memory are drawn with point filtering, a texel to a pixel, onto a second F16F16F16F16
// surface, whose halves show the values the texture gave, signed ones included.
//
// A texel of a 4 byte format covers half a surface pixel, so texels 0 and 1 read the first pixel's
// red and green halves, then its blue and alpha. A 2 byte format reads one half per texel. A Vita
// gives a different blue and alpha in every run for formats of one or two channels, so only their
// red and green are printed.
//
// A Vita reads the signed 8 bit formats as signed, and the U16U16 and S16S16 textures give zeros in
// every channel, likely because the texture shader was not compiled for them.
#include "render.h"
#include "test.h"

#define PIXEL_BYTES 8
// The colors of the first pixels, with halves whose bytes differ as signed and unsigned values
static const float source_color[4] = { 0.5f, -0.25f, 1.0f, -2.0f };

static const struct {
    SceGxmTextureFormat format;
    const char *name;
    int bytes; // per texel
    int channels;
} formats[] = {
    { SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, "U8U8U8U8_ABGR", 4, 4 },
    { SCE_GXM_TEXTURE_FORMAT_S8S8S8S8_ABGR, "S8S8S8S8_ABGR", 4, 4 },
    { SCE_GXM_TEXTURE_FORMAT_U16U16_00GR, "U16U16_00GR", 4, 2 },
    { SCE_GXM_TEXTURE_FORMAT_S16S16_00GR, "S16S16_00GR", 4, 2 },
    { SCE_GXM_TEXTURE_FORMAT_F16F16_00GR, "F16F16_00GR", 4, 2 },
    { SCE_GXM_TEXTURE_FORMAT_U8U8_00GR, "U8U8_00GR", 2, 2 },
    { SCE_GXM_TEXTURE_FORMAT_S8S8_00GR, "S8S8_00GR", 2, 2 },
};
#define FORMAT_COUNT (int)(sizeof(formats) / sizeof(formats[0]))
// Texels read for each format, from the start of the surface
#define TEXELS 4

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    unsigned short *source = render_uncached_surface_memory(RENDER_WIDTH * RENDER_HEIGHT * PIXEL_BYTES);
    unsigned short *dest = render_uncached_surface_memory(RENDER_WIDTH * RENDER_HEIGHT * PIXEL_BYTES);
    if (source == NULL || dest == NULL)
        test_exit();
    SceGxmColorSurface source_surface, dest_surface;
    PRINT("set up the source surface",
          sceGxmColorSurfaceInit(&source_surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, RENDER_WIDTH,
                                 RENDER_HEIGHT, RENDER_WIDTH, source));
    PRINT("set up the destination surface",
          sceGxmColorSurfaceInit(&dest_surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, RENDER_WIDTH,
                                 RENDER_HEIGHT, RENDER_WIDTH, dest));
    SceGxmFragmentProgram *clear_half = render_clear_program_format(SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4);
    SceGxmFragmentProgram *texture_half = render_texture_program_format(SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4);
    PRINT("make the half fragment programs", clear_half != NULL && texture_half != NULL);

    render_begin_full_surface(&source_surface);
    render_clear_float(clear_half, source_color);
    PRINT("draw the source", render_end_surface());
    PRINT("source halves 0, 1", (source[0] << 16) | source[1]);
    PRINT("source halves 2, 3", (source[2] << 16) | source[3]);

    static const float zero[4] = { 0, 0, 0, 0 };
    for (int i = 0; i < FORMAT_COUNT; i++) {
        // A row of the texture is a row of the surface
        const int width = RENDER_WIDTH * PIXEL_BYTES / formats[i].bytes;
        SceGxmTexture texture;
        const int init = sceGxmTextureInitLinearStrided(&texture, source, formats[i].format, width, RENDER_HEIGHT,
                                                        RENDER_WIDTH * PIXEL_BYTES);
        if (init < 0) {
            PRINTF(init, "set up a %s texture", formats[i].name);
            continue;
        }
        sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
        sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);

        render_begin_full_surface(&dest_surface);
        render_clear_float(clear_half, zero);
        // TEXELS texels of the first row onto TEXELS pixels, sampled at their centers
        render_textured_rect(texture_half, &texture, 0, 0, TEXELS, 1, 0, 0, (float)TEXELS / width,
                             1.0f / RENDER_HEIGHT);
        const int drawn = render_end_surface();
        if (drawn < 0)
            PRINTF(drawn, "draw the %s texture", formats[i].name);

        for (int t = 0; t < TEXELS; t++) {
            const unsigned short *pixel = dest + t * 4;
            PRINTF((pixel[0] << 16) | pixel[1], "%s texel %d: red, green", formats[i].name, t);
            if (formats[i].channels == 4)
                PRINTF((pixel[2] << 16) | pixel[3], "%s texel %d: blue, alpha", formats[i].name, t);
        }
    }

    test_exit();
    return 0;
}
