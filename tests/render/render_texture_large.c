// Large swizzled and tiled textures. 32 by 32 of their texels, from all over the texture with its corners, are drawn as
// one pixel each. The same texels are then drawn from a linear texture of 32 by 32 texels.
//
// A line says how many of the 1024 pixels have the same color with both textures, and has the colors of the first, the
// second and the last pixel. Texels next to each other in memory are always different.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "test.h"

#define SIZE 32
#define TEXTURE_BYTES (2 * 1024 * 1024)
#define SMALL_BYTES (SIZE * SIZE * 8)
#define SURFACE_BYTES (SIZE * SIZE * 4)

enum layout { SWIZZLED, ARBITRARY, TILED };

static const char *const layout_names[] = { "swizzled", "swizzled arbitrary", "tiled" };

static const struct texture_case {
    const char *name;
    SceGxmTextureFormat format;
    int bits;
    enum layout layout;
    unsigned short width, height;
} cases[] = {
    { "U8U3U3U2", SCE_GXM_TEXTURE_FORMAT_U8U3U3U2_ARGB, 16, SWIZZLED, 1024, 1024 },
    { "U8U3U3U2", SCE_GXM_TEXTURE_FORMAT_U8U3U3U2_ARGB, 16, TILED, 1024, 1024 },
    { "U8U3U3U2", SCE_GXM_TEXTURE_FORMAT_U8U3U3U2_ARGB, 16, ARBITRARY, 1000, 600 },
    { "U8", SCE_GXM_TEXTURE_FORMAT_U8_1RRR, 8, SWIZZLED, 1024, 2048 },
    { "U8", SCE_GXM_TEXTURE_FORMAT_U8_1RRR, 8, TILED, 1500, 1000 },
    { "P4", SCE_GXM_TEXTURE_FORMAT_P4_ABGR, 4, SWIZZLED, 1024, 1024 },
    { "P8", SCE_GXM_TEXTURE_FORMAT_P8_ABGR, 8, SWIZZLED, 1024, 1024 },
    { "P8", SCE_GXM_TEXTURE_FORMAT_P8_ABGR, 8, ARBITRARY, 960, 544 },
    { "U5U6U5", SCE_GXM_TEXTURE_FORMAT_U5U6U5_RGB, 16, SWIZZLED, 2048, 512 },
    { "U1U5U5U5", SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ARGB, 16, SWIZZLED, 1024, 1024 },
    { "U1U5U5U5", SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ARGB, 16, TILED, 960, 544 },
    { "U4U4U4U4", SCE_GXM_TEXTURE_FORMAT_U4U4U4U4_ARGB, 16, SWIZZLED, 1024, 1024 },
    { "U8U8U8", SCE_GXM_TEXTURE_FORMAT_U8U8U8_BGR, 24, SWIZZLED, 512, 1024 },
    { "U8U8U8", SCE_GXM_TEXTURE_FORMAT_U8U8U8_BGR, 24, TILED, 700, 500 },
    { "U8U8U8U8", SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 32, SWIZZLED, 1024, 512 },
    { "U8U8U8U8", SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 32, ARBITRARY, 500, 1000 },
    { "U2F10F10F10", SCE_GXM_TEXTURE_FORMAT_U2F10F10F10_ABGR, 32, SWIZZLED, 512, 1024 },
    { "U2F10F10F10", SCE_GXM_TEXTURE_FORMAT_U2F10F10F10_ABGR, 32, TILED, 600, 800 },
    { "F16F16F16F16", SCE_GXM_TEXTURE_FORMAT_F16F16F16F16_ABGR, 64, SWIZZLED, 512, 512 },
};

static unsigned int next_power_of_two(unsigned int x) {
    unsigned int p = 1;
    while (p < x)
        p *= 2;
    return p;
}

// Morton order with y in bit 0 over squares of the smaller side, one square after the other
static unsigned int morton(unsigned int x, unsigned int y, unsigned int width, unsigned int height) {
    const unsigned int side = width < height ? width : height;
    unsigned int place = (x / side + y / side) * side * side;
    for (unsigned int bit = 0; (1u << bit) < side; bit++)
        place |= (y >> bit & 1) << (2 * bit) | (x >> bit & 1) << (2 * bit + 1);
    return place;
}

// How many texels before this one the memory of the texture has
static unsigned int get_place(const struct texture_case *c, unsigned int x, unsigned int y) {
    if (c->layout == TILED)
        return (y / 32 * ((c->width + 31) / 32) + x / 32) * 32 * 32 + y % 32 * 32 + x % 32;
    return morton(x, y, next_power_of_two(c->width), next_power_of_two(c->height));
}

static unsigned int get_random(unsigned int i) {
    i *= 2654435761u;
    return i ^ i >> 15;
}

// The bits of the texel that is at this place of the large texture. The floats are all from 0 to 2.
static void write_texel(const struct texture_case *c, void *memory, unsigned int to, unsigned int place) {
    unsigned char *bytes = memory;
    unsigned int words[2] = { get_random(place * 2), get_random(place * 2 + 1) };
    if (c->format == SCE_GXM_TEXTURE_FORMAT_U2F10F10F10_ABGR)
        words[0] &= 0xDFF7FDFF;
    if (c->format == SCE_GXM_TEXTURE_FORMAT_F16F16F16F16_ABGR) {
        words[0] &= 0x3FFF3FFF;
        words[1] &= 0x3FFF3FFF;
    }
    if (c->bits == 4)
        bytes[to / 2] = to % 2 == 0 ? words[0] & 15 : (bytes[to / 2] & 15) | (words[0] & 15) << 4;
    else
        memcpy(bytes + to * c->bits / 8, words, c->bits / 8);
}

static int set_points(SceGxmTexture *texture, const unsigned int *palette) {
    int error = sceGxmTextureSetMinFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT);
    const unsigned int format = sceGxmTextureGetFormat(texture);
    if (error == 0 && (format == SCE_GXM_TEXTURE_FORMAT_P4_ABGR || format == SCE_GXM_TEXTURE_FORMAT_P8_ABGR))
        error = sceGxmTextureSetPalette(texture, palette);
    return error;
}

static unsigned int get_sample(unsigned int i, unsigned int size) {
    return (i * (size - 1) + (SIZE - 1) / 2) / (SIZE - 1);
}

static void run_case(const struct texture_case *c, SceGxmRenderTarget *target, const SceGxmColorSurface *surface,
                     volatile unsigned int *pixels, void *large_memory, void *small_memory,
                     const unsigned int *palette) {
    static unsigned int large_pixels[SIZE * SIZE];
    static render_texture_vertex vertices[SIZE * SIZE * 6];

    for (unsigned int i = 0; i < TEXTURE_BYTES * 8u / c->bits; i++)
        write_texel(c, large_memory, i, i);
    int count = 0;
    for (unsigned int y = 0; y < SIZE; y++) {
        for (unsigned int x = 0; x < SIZE; x++) {
            const unsigned int column = get_sample(x, c->width), row = get_sample(y, c->height);
            write_texel(c, small_memory, y * SIZE + x, get_place(c, column, row));
            static const unsigned char corners[6][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 0, 1 }, { 1, 0 }, { 1, 1 } };
            for (int i = 0; i < 6; i++)
                vertices[count++] = (render_texture_vertex){ x + corners[i][0], y + corners[i][1], 0.5f,
                                                             (column + 0.5f) / c->width, (row + 0.5f) / c->height };
        }
    }

    SceGxmTexture large, small;
    int error = -1;
    switch (c->layout) {
    case SWIZZLED: error = sceGxmTextureInitSwizzled(&large, large_memory, c->format, c->width, c->height, 0); break;
    case ARBITRARY:
        error = sceGxmTextureInitSwizzledArbitrary(&large, large_memory, c->format, c->width, c->height, 0);
        break;
    case TILED: error = sceGxmTextureInitTiled(&large, large_memory, c->format, c->width, c->height, 0); break;
    }
    if (error == 0)
        error = sceGxmTextureInitLinear(&small, small_memory, c->format, SIZE, SIZE, 0);
    if (error == 0)
        error = set_points(&large, palette);
    if (error == 0)
        error = set_points(&small, palette);

    int right = 0;
    SceGxmFragmentProgram *program = render_texture_program(NULL);
    for (int pass = 0; pass < 2 && error == 0; pass++) {
        // A pixel that one of the scenes doesn't draw has another color than in the other scene
        for (int i = 0; i < SIZE * SIZE; i++)
            pixels[i] = ~large_pixels[i];
        error = render_begin_surface(target, NULL, surface, NULL, SIZE, SIZE);
        if (error != 0)
            break;
        if (pass == 0) {
            render_textured(program, &large, SCE_GXM_PRIMITIVE_TRIANGLES, vertices, count / 2);
            render_textured(program, &large, SCE_GXM_PRIMITIVE_TRIANGLES, vertices + count / 2, count / 2);
        } else {
            render_textured_rect(program, &small, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
        }
        error = render_end_surface();
        for (int i = 0; i < SIZE * SIZE; i++) {
            if (pass == 0)
                large_pixels[i] = pixels[i];
            else
                right += large_pixels[i] == pixels[i];
        }
    }
    char line[200];
    const int length = sceClibSnprintf(line, sizeof(line), "%s, %s, %dx%d: 0x%08x, %d the same, 0x%08x 0x%08x 0x%08x\n",
                                       c->name, layout_names[c->layout], c->width, c->height, error, right,
                                       large_pixels[0], large_pixels[1], large_pixels[SIZE * SIZE - 1]);
    test_output(line, length);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int errors[3] = { 0 };
    void *large = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, TEXTURE_BYTES, &errors[0]);
    void *small = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SMALL_BYTES, &errors[1]);
    void *pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SURFACE_BYTES, &errors[2]);
    PRINT("allocate the large texture", errors[0]);
    PRINT("allocate the small texture", errors[1]);
    PRINT("allocate the surface", errors[2]);
    SceGxmRenderTarget *target;
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    unsigned int *palette = render_texture_memory(256 * sizeof(*palette));
    if (large == NULL || small == NULL || pixels == NULL || created < 0 || palette == NULL)
        test_exit();
    for (int i = 0; i < 256; i++)
        palette[i] = get_random(i + 1);
    SceGxmColorSurface surface;
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_U8U8U8U8_ABGR, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                            SIZE, SIZE, pixels);
    PRINT("initialize the surface", init);

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        run_case(&cases[i], target, &surface, pixels, large, small, palette);
    test_exit();
    return 0;
}
