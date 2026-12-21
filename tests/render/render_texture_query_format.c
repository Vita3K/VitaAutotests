// What the texture unit returns to a fragment shader for each type a texture query can ask for, from
// textures of 8, 16 and 32 bit components. The shaders are texture_f with its query asking for float,
// half (as texture_f does), and the types 1 and 0. They have no instructions, so the pixel, on an
// F16F16F16F16 surface, holds the first two registers the query filled, bit for bit.
//
// Each texture is drawn with its own copy of the shader, which differs only in its binary GUID, so that an
// emulator that translates a shader for the formats of the textures it first meets can be checked too.
//
// A texel goes to a pixel with point filtering, four texels of each texture. Each line holds one
// register. A Vita gives a different blue and alpha in every run for formats of one or two channels,
// so their second register is printed only where it holds green, for a float query. A half query of a
// texture of four 16 bit integers leaves a different second register in every run too, so it isn't printed.
#include <stdlib.h>

#include "render.h"
#include "test.h"

#define PIXEL_BYTES 8
#define SIZE 8
#define TEXELS 4

static const struct {
    SceGxmTextureFormat format;
    const char *name;
    int bytes; // per texel
    int channels;
    // The first TEXELS texels, which repeat over the texture
    unsigned char texels[TEXELS][8];
} formats[] = {
    { SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, "U8U8U8U8_ABGR", 4, 4,
      { { 0x00, 0xFF, 0x80, 0x40 }, { 0x01, 0x7F, 0xC0, 0x20 }, { 0x12, 0x34, 0x56, 0x78 }, { 0xFE, 0xDC, 0xBA, 0x98 } } },
    { SCE_GXM_TEXTURE_FORMAT_U16U16_00GR, "U16U16_00GR", 4, 2,
      { { 0x00, 0x00, 0xFF, 0xFF }, { 0x00, 0x80, 0x00, 0x40 }, { 0x34, 0x12, 0xDC, 0xFE }, { 0x01, 0x00, 0xFF, 0x7F } } },
    { SCE_GXM_TEXTURE_FORMAT_S16S16_00GR, "S16S16_00GR", 4, 2,
      { { 0x00, 0x00, 0xFF, 0xFF }, { 0x00, 0x80, 0x00, 0x40 }, { 0x34, 0x12, 0xDC, 0xFE }, { 0x01, 0x00, 0xFF, 0x7F } } },
    { SCE_GXM_TEXTURE_FORMAT_U16U16U16U16_ABGR, "U16U16U16U16_ABGR", 8, 4,
      { { 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x80, 0x00, 0x40 },
        { 0x34, 0x12, 0xDC, 0xFE, 0x01, 0x00, 0xFF, 0x7F },
        { 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x40, 0x00, 0x80 },
        { 0x01, 0x00, 0xFF, 0x7F, 0x34, 0x12, 0xDC, 0xFE } } },
    { SCE_GXM_TEXTURE_FORMAT_S16S16S16S16_ABGR, "S16S16S16S16_ABGR", 8, 4,
      { { 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x80, 0x00, 0x40 },
        { 0x34, 0x12, 0xDC, 0xFE, 0x01, 0x00, 0xFF, 0x7F },
        { 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x40, 0x00, 0x80 },
        { 0x01, 0x00, 0xFF, 0x7F, 0x34, 0x12, 0xDC, 0xFE } } },
    // Halves 1, -1, 0.5, 65504, then 0.25, 2, -0.5, 6e-8
    { SCE_GXM_TEXTURE_FORMAT_F16F16F16F16_ABGR, "F16F16F16F16_ABGR", 8, 4,
      { { 0x00, 0x3C, 0x00, 0xBC, 0x00, 0x38, 0xFF, 0x7B },
        { 0x00, 0x34, 0x00, 0x40, 0x00, 0xB8, 0x01, 0x00 },
        { 0x00, 0x3C, 0x00, 0xBC, 0x00, 0x38, 0xFF, 0x7B },
        { 0x00, 0x34, 0x00, 0x40, 0x00, 0xB8, 0x01, 0x00 } } },
    // Floats 1.5, 70000, -2, 1e-8
    { SCE_GXM_TEXTURE_FORMAT_F32_000R, "F32_000R", 4, 1,
      { { 0x00, 0x00, 0xC0, 0x3F }, { 0x00, 0xB8, 0x88, 0x47 }, { 0x00, 0x00, 0x00, 0xC0 }, { 0x77, 0xCC, 0x2B, 0x32 } } },
    // Floats (1.5, 70000), (-2, 1e-8)
    { SCE_GXM_TEXTURE_FORMAT_F32F32_00GR, "F32F32_00GR", 8, 2,
      { { 0x00, 0x00, 0xC0, 0x3F, 0x00, 0xB8, 0x88, 0x47 },
        { 0x00, 0x00, 0x00, 0xC0, 0x77, 0xCC, 0x2B, 0x32 },
        { 0x00, 0x00, 0xC0, 0x3F, 0x00, 0xB8, 0x88, 0x47 },
        { 0x00, 0x00, 0x00, 0xC0, 0x77, 0xCC, 0x2B, 0x32 } } },
};
#define FORMAT_COUNT (int)(sizeof(formats) / sizeof(formats[0]))

static const struct {
    const SceGxmProgram *const *gxp;
    const char *name;
    int is_float;
    int is_half;
} queries[] = {
    { &texture_float_query_f_gxp, "float", 1, 0 },
    { &texture_half_query_f_gxp, "half", 0, 1 },
    { &texture_type1_query_f_gxp, "type 1", 0, 0 },
    { &texture_type0_query_f_gxp, "type 0", 0, 0 },
};
#define QUERY_COUNT (int)(sizeof(queries) / sizeof(queries[0]))

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    unsigned short *surface_data = render_uncached_surface_memory(RENDER_WIDTH * RENDER_HEIGHT * PIXEL_BYTES);
    if (surface_data == NULL)
        test_exit();
    SceGxmColorSurface surface;
    PRINT("set up an F16F16F16F16 color surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, RENDER_WIDTH,
                                 RENDER_HEIGHT, RENDER_WIDTH, surface_data));
    SceGxmFragmentProgram *clear_half = render_clear_program_format(SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4);
    PRINT("make the clear program", clear_half != NULL);

    SceGxmTexture textures[FORMAT_COUNT];
    for (int i = 0; i < FORMAT_COUNT; i++) {
        unsigned char *data = render_texture_memory(SIZE * SIZE * formats[i].bytes);
        if (data == NULL)
            test_exit();
        for (int t = 0; t < SIZE * SIZE; t++)
            sceClibMemcpy(data + t * formats[i].bytes, formats[i].texels[t % TEXELS], formats[i].bytes);
        const int init = sceGxmTextureInitLinear(&textures[i], data, formats[i].format, SIZE, SIZE, 0);
        if (init < 0)
            PRINTF(init, "set up a %s texture", formats[i].name);
        sceGxmTextureSetMinFilter(&textures[i], SCE_GXM_TEXTURE_FILTER_POINT);
        sceGxmTextureSetMagFilter(&textures[i], SCE_GXM_TEXTURE_FILTER_POINT);
    }

    static const float zero[4] = { 0, 0, 0, 0 };
    for (int q = 0; q < QUERY_COUNT; q++) {
        SceGxmFragmentProgram *programs[FORMAT_COUNT];
        const SceGxmProgram *gxp = *queries[q].gxp;
        const unsigned int gxp_size = sceGxmProgramGetSize(gxp);
        int made = 1;
        for (int i = 0; i < FORMAT_COUNT; i++) {
            unsigned char *copy = malloc(gxp_size);
            sceClibMemcpy(copy, gxp, gxp_size);
            copy[0x0C] ^= i + 1; // the binary GUID
            programs[i] = render_texture_program_from((const SceGxmProgram *)copy, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4);
            made &= programs[i] != NULL;
        }
        if (!made) {
            PRINTF(-1, "make the %s query programs", queries[q].name);
            continue;
        }

        render_begin_full_surface(&surface);
        render_clear_float(clear_half, zero);
        // The first TEXELS texels of each texture in a row of TEXELS pixels, one row a texture
        for (int i = 0; i < FORMAT_COUNT; i++)
            render_textured_rect(programs[i], &textures[i], 0, i, TEXELS, i + 1, 0, 0, (float)TEXELS / SIZE,
                                 1.0f / SIZE);
        const int drawn = render_end_surface();
        if (drawn < 0)
            PRINTF(drawn, "draw with the %s query", queries[q].name);

        for (int i = 0; i < FORMAT_COUNT; i++) {
            int registers = (formats[i].channels == 4 || (queries[q].is_float && formats[i].channels >= 2)) ? 2 : 1;
            if (queries[q].is_half && formats[i].bytes == 8 && formats[i].format != SCE_GXM_TEXTURE_FORMAT_F16F16F16F16_ABGR)
                registers = 1;
            for (int t = 0; t < TEXELS; t++) {
                const unsigned short *pixel = surface_data + (i * RENDER_WIDTH + t) * 4;
                for (int r = 0; r < registers; r++)
                    PRINTF((pixel[r * 2 + 1] << 16) | pixel[r * 2], "%s query, %s texel %d: register %d", queries[q].name,
                           formats[i].name, t, r);
            }
        }
    }

    test_exit();
    return 0;
}
