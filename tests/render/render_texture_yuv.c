// What a shader reads from YUV textures: the packed 4:2:2 formats and the 4:2:0 ones with two and three planes, with
// both color conversions of the GPU. CSC0 is BT.601 and CSC1 is BT.709 until sceGxmSetYuvProfile() changes them.
// The names of the formats go from the last byte in memory to the first: YVU420P2 has U before V in each pair, and
// YUYV422 has V, the first Y, U and the second Y. YUV420P3 has the plane of U first, YVU420P3 the one of V.
// A texture has blocks of 8x8 texels, all with the same Y, U and V. It is drawn with one pixel for each texel. The test
// prints the pixel in the middle of each block for YVU420P2 with all four conversions, and for the other formats how
// many blocks differ from the YVU420P2 texture with the same conversion. The 4:2:0 formats also have cases with other
// sizes and with more levels.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

// vitasdk has a stub for it but no prototype
int sceGxmTextureSetLodMin(SceGxmTexture *texture, unsigned int lodMin);

#define WIDTH 64
#define HEIGHT 32
#define BLOCK 8
#define COLUMNS (WIDTH / BLOCK)
#define BLOCKS 32
#define TEXTURE_BYTES (64 * 1024)

static const unsigned char colors[BLOCKS][3] = {
    { 16, 128, 128 },  { 235, 128, 128 }, { 0, 128, 128 },   { 255, 128, 128 }, { 126, 128, 128 }, { 81, 90, 240 },
    { 145, 54, 34 },   { 41, 240, 110 },  { 210, 16, 146 },  { 170, 166, 16 },  { 106, 202, 222 }, { 128, 16, 128 },
    { 128, 240, 128 }, { 128, 128, 16 },  { 128, 128, 240 }, { 128, 0, 255 },   { 128, 255, 0 },   { 235, 240, 240 },
    { 16, 16, 16 },    { 17, 129, 127 },  { 18, 127, 129 },  { 100, 120, 140 }, { 60, 140, 120 },  { 200, 110, 150 },
    { 50, 100, 200 },  { 90, 200, 100 },  { 180, 60, 90 },   { 220, 90, 60 },   { 30, 150, 170 },  { 150, 180, 180 },
    { 110, 30, 220 },  { 75, 75, 75 },
};

static unsigned char *texels;
static volatile unsigned int *pixels;
static SceGxmColorSurface surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
// The colors of the last YVU420P2 texture with CSC0 and with CSC1
static unsigned int expected[2][BLOCKS];

// Component c (Y, U or V) of the texel at (x, y)
static unsigned char component(int x, int y, int c) {
    return colors[y / BLOCK * COLUMNS + x / BLOCK][c];
}

// A plane of the texture, which starts offset bytes into it. Each of its texels is the first one of a block of step x
// step texels.
static void write_plane(unsigned int offset, int stride, int width, int height, int step, int components,
                        const int *order) {
    for (int y = 0; y < height / step; y++)
        for (int x = 0; x < width / step; x++)
            for (int i = 0; i < components; i++)
                texels[offset + y * stride + x * components + i] = component(x * step, y * step, order[i]);
}

static const int luminance[1] = { 0 }, u_first[2] = { 1, 2 }, v_first[2] = { 2, 1 };

// Where the planes of a level are. The first one starts offset bytes into the texture, the second one y_size bytes
// later and the third one chroma_size bytes after that. The rows of the last two have chroma_stride bytes, or as many
// pairs of U and V if they are one plane.
struct layout {
    unsigned int offset;
    int stride, chroma_stride;
    unsigned int y_size, chroma_size;
};

static void write_planar(const int *order, int planes, int width, int height, const struct layout *layout) {
    const unsigned int chroma = layout->offset + layout->y_size;
    write_plane(layout->offset, layout->stride, width, height, 1, 1, luminance);
    if (planes == 2) {
        write_plane(chroma, layout->chroma_stride * 2, width, height, 2, 2, order);
        return;
    }
    write_plane(chroma, layout->chroma_stride, width, height, 2, 1, &order[0]);
    write_plane(chroma + layout->chroma_size, layout->chroma_stride, width, height, 2, 1, &order[1]);
}

// Without mipmaps the planes follow each other
static const struct layout without_mipmaps = { 0, WIDTH, WIDTH / 2, WIDTH * HEIGHT, WIDTH * HEIGHT / 4 };

static void clear_texels(void) {
    sceClibMemset(texels, 0x5A, TEXTURE_BYTES);
}

// order has the component of each of the four bytes that two texels share
static void write_packed(const int *order, int stride) {
    clear_texels();
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH * 2; x++)
            texels[y * stride + x] = component(x / 4 * 2, y, order[x % 4]);
}

static unsigned int block_color(int block) {
    return pixels[(block / COLUMNS * BLOCK + BLOCK / 2) * WIDTH + block % COLUMNS * BLOCK + BLOCK / 2];
}

// Draws the texture, and counts the pixels that are not like the middle of their block
static void draw(const char *name, const SceGxmTexture *texture, int error, int width, int height) {
    for (int i = 0; i < WIDTH * HEIGHT; i++)
        pixels[i] = 0x5A5A5A5A;
    if (error == 0)
        error = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
    if (error == 0) {
        render_textured_rect(program, texture, 0, 0, width, height, 0, 0, 1, 1);
        error = render_end_surface();
    }
    PRINTF(error, "%s: draw", name);
    int uneven = 0;
    for (int y = 0; y < height / BLOCK * BLOCK; y++)
        for (int x = 0; x < width / BLOCK * BLOCK; x++)
            uneven += pixels[y * WIDTH + x] != block_color(y / BLOCK * COLUMNS + x / BLOCK);
    PRINTF(uneven, "%s: pixels that differ from the middle of their block", name);
}

static int init_texture(SceGxmTexture *texture, SceGxmTextureFormat format, int width, int height, int mip_count) {
    return sceGxmTextureInitLinear(texture, texels, format, width, height, mip_count);
}

// The colors of a YVU420P2 texture with the conversion csc
static void print_colors(const char *name, int csc) {
    clear_texels();
    write_planar(u_first, 2, WIDTH, HEIGHT, &without_mipmaps);
    SceGxmTexture texture;
    const int error = init_texture(
        &texture, csc ? SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC1 : SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC0, WIDTH, HEIGHT, 0);
    draw(name, &texture, error, WIDTH, HEIGHT);
    for (int block = 0; block < BLOCKS; block++) {
        expected[csc][block] = block_color(block);
        PRINTF(expected[csc][block], "%s: Y %d, U %d, V %d", name, colors[block][0], colors[block][1],
               colors[block][2]);
    }
}

static void compare_colors(const char *name, const SceGxmTexture *texture, int error, int csc, int width, int height) {
    draw(name, texture, error, width, height);
    int different = 0;
    for (int y = 0; y < height / BLOCK; y++)
        for (int x = 0; x < width / BLOCK; x++)
            different += block_color(y * COLUMNS + x) != expected[csc][y * COLUMNS + x];
    PRINTF(different, "%s: blocks with another color than YVU420P2", name);
}

#define PLANAR(f, order, planes)                                                                                      \
    { #f, { SCE_GXM_TEXTURE_FORMAT_##f##_CSC0, SCE_GXM_TEXTURE_FORMAT_##f##_CSC1 }, order, planes }

static const struct planar_format {
    const char *name;
    SceGxmTextureFormat formats[2];
    const int *order;
    int planes;
} planar_formats[] = {
    PLANAR(YVU420P2, u_first, 2),
    PLANAR(YUV420P2, v_first, 2),
    PLANAR(YUV420P3, u_first, 3),
    PLANAR(YVU420P3, v_first, 3),
};

// The rows of each plane are a multiple of 8 texels long. With a mip count of 1 or more the planes and the levels are
// as far apart as in a texture whose sides are the next powers of two.
static const struct planar_level {
    const char *name;
    int width, height, mip_count;
    int index;
    struct layout layout;
} planar_levels[] = {
    { "40x24", 40, 24, 0, 0, { 0, 40, 24, 40 * 24, 0 } },
    { "44x24, 1 mipmap", 44, 24, 1, 0, { 0, 48, 24, 64 * 32, 32 * 16 } },
    { "40x24, 1 mipmap", 40, 24, 1, 0, { 0, 40, 24, 64 * 32, 32 * 16 } },
    { "80x48, second level", 80, 48, 2, 1, { 128 * 64 * 3 / 2, 40, 24, 64 * 32, 32 * 16 } },
    // U and V have 4x8 texels here
    { "32x64, third level", 32, 64, 3, 2, { (32 * 64 + 16 * 32) * 3 / 2, 8, 8, 8 * 16, 8 * 8 } },
};

#define PACKED(f, ...)                                                                                                \
    { #f, { SCE_GXM_TEXTURE_FORMAT_##f##_CSC0, SCE_GXM_TEXTURE_FORMAT_##f##_CSC1 }, { __VA_ARGS__ } }

static const struct packed_format {
    const char *name;
    SceGxmTextureFormat formats[2];
    // The component of each byte: 0 is Y, 1 is U and 2 is V
    int order[4];
} packed_formats[] = {
    PACKED(YUYV422, 2, 0, 1, 0),
    PACKED(YVYU422, 1, 0, 2, 0),
    PACKED(UYVY422, 0, 2, 0, 1),
    PACKED(VYUY422, 0, 1, 0, 2),
};

int main(void) {
    int error = render_init();
    PRINT("set up rendering", error);
    if (error < 0)
        test_exit();
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, WIDTH * HEIGHT * 4, &error);
    PRINT("make the surface memory", error);
    texels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, TEXTURE_BYTES, &error);
    PRINT("make the texture memory", error);
    program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("make the fragment program", error);
    PRINT("make the render target", render_create_target(WIDTH, HEIGHT, &target));
    if (pixels == NULL || texels == NULL || program == NULL || target == NULL)
        test_exit();
    PRINT("make the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_U8U8U8U8_ABGR, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH, HEIGHT,
                                 WIDTH, (void *)pixels));

    print_colors("CSC0", 0);
    print_colors("CSC1", 1);

    char name[64];
    SceGxmTexture texture;
    for (unsigned int f = 0; f < sizeof(planar_formats) / sizeof(planar_formats[0]); f++) {
        const struct planar_format *format = &planar_formats[f];
        for (int csc = 0; csc < 2; csc++) {
            clear_texels();
            write_planar(format->order, format->planes, WIDTH, HEIGHT, &without_mipmaps);
            sceClibSnprintf(name, sizeof(name), "%s_CSC%d", format->name, csc);
            error = init_texture(&texture, format->formats[csc], WIDTH, HEIGHT, 0);
            compare_colors(name, &texture, error, csc, WIDTH, HEIGHT);
        }
        for (unsigned int i = 0; i < sizeof(planar_levels) / sizeof(planar_levels[0]); i++) {
            const struct planar_level *level = &planar_levels[i];
            // Without mipmaps three planes need a width that is a multiple of 16
            if (format->planes == 3 && level->mip_count == 0)
                continue;
            const int width = level->width >> level->index, height = level->height >> level->index;
            clear_texels();
            write_planar(format->order, format->planes, width, height, &level->layout);
            sceClibSnprintf(name, sizeof(name), "%s_CSC0, %s", format->name, level->name);
            error = init_texture(&texture, format->formats[0], level->width, level->height, level->mip_count);
            if (error == 0)
                error = sceGxmTextureSetLodBias(&texture, 0);
            if (error == 0)
                error = sceGxmTextureSetLodMin(&texture, level->index);
            compare_colors(name, &texture, error, 0, width, height);
        }
    }
    for (unsigned int f = 0; f < sizeof(packed_formats) / sizeof(packed_formats[0]); f++) {
        const struct packed_format *format = &packed_formats[f];
        for (int csc = 0; csc < 2; csc++) {
            write_packed(format->order, WIDTH * 2);
            sceClibSnprintf(name, sizeof(name), "%s_CSC%d", format->name, csc);
            error = init_texture(&texture, format->formats[csc], WIDTH, HEIGHT, 1);
            compare_colors(name, &texture, error, csc, WIDTH, HEIGHT);
        }
    }
    write_packed(packed_formats[0].order, WIDTH * 2 + 48);
    error = sceGxmTextureInitLinearStrided(&texture, texels, SCE_GXM_TEXTURE_FORMAT_YUYV422_CSC0, WIDTH, HEIGHT,
                                           WIDTH * 2 + 48);
    compare_colors("YUYV422_CSC0 with a stride", &texture, error, 0, WIDTH, HEIGHT);

    PRINT("set CSC0 to BT.601 full range",
          sceGxmSetYuvProfile(render_context, 0, SCE_GXM_YUV_PROFILE_BT601_FULL_RANGE));
    PRINT("set CSC1 to BT.709 full range",
          sceGxmSetYuvProfile(render_context, 1, SCE_GXM_YUV_PROFILE_BT709_FULL_RANGE));
    print_colors("CSC0, BT.601 full range", 0);
    print_colors("CSC1, BT.709 full range", 1);
    test_exit();
    return 0;
}
