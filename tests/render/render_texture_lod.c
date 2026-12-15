// Mipmaps: which level a Vita samples and how it blends two of them, from the size a texel covers on
// screen. A 256x256 swizzled texture with all 9 levels, each level in one color: red tells the level,
// 28 a level, and blue is 0 and 255 by turns, so where two levels blend blue shows the weight of each.
// Captures:
// - filters: rectangles each at one level of detail, from -0.5 to 4.5 in steps of 1/8, for the min
//   filters point, linear, mipmap point and mipmap linear, with the mip filter off and on
// - anisotropic: the same with a texel covering 2, 4 and 16 times as much across as down, and the
//   other way
// - bias: the same with each LOD bias, at every eighth of its range
// - perspective: a floor going into the distance, repeating the texture
// - content: a second texture whose texels hold their level, x and y, drawn so each level is close to
//   a texel a pixel, which shows which texels each level samples
#include "capture.h"
#include "render.h"
#include "test.h"

#define SIZE 256
#define LEVELS 9
#define ROW 12

static SceGxmFragmentProgram *textured;

static unsigned int part1by1(unsigned int x) {
    x &= 0xFFFF;
    x = (x ^ (x << 8)) & 0x00FF00FF;
    x = (x ^ (x << 4)) & 0x0F0F0F0F;
    x = (x ^ (x << 2)) & 0x33333333;
    x = (x ^ (x << 1)) & 0x55555555;
    return x;
}

// Where texel (x, y) of a square level is in swizzled order
static unsigned int swizzle(unsigned int x, unsigned int y) {
    return part1by1(x) << 1 | part1by1(y);
}

// Fills the levels of a square texture, which follow each other from the largest
static void fill(unsigned int *data, unsigned int (*texel)(int level, int x, int y)) {
    for (int level = 0, size = SIZE; level < LEVELS; level++, size /= 2) {
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++)
                data[swizzle(x, y)] = texel(level, x, y);
        data += size * size;
    }
}

static unsigned int level_color(int level, int x, int y) {
    (void)x;
    (void)y;
    return 0xFF000000 | ((level & 1) ? 0xFF0000 : 0) | 0x4000 | level * 28;
}

static unsigned int content_color(int level, int x, int y) {
    const int scale = 1 << level;
    return 0xFF000000 | (y * scale) << 16 | (x * scale) << 8 | level * 28;
}

// A rectangle width by height at (x, y), where a texel covers across by down pixels
static void rect(const SceGxmTexture *texture, float x, float y, float width, float height, float across,
                 float down) {
    const float u0 = 0.1f, v0 = 0.2f;
    render_textured_rect(textured, texture, x, y, x + width, y + height, u0, v0, u0 + width / (across * SIZE),
                         v0 + height / (down * SIZE));
}

// The size of a texel on screen at a level of detail of k/8
static float texel_size(int k) {
    float size = 1;
    // 2 to the power -k/8, without the math library
    static const float eighths[8] = { 1.0f, 0.917004f, 0.840896f, 0.771105f, 0.707107f, 0.648420f, 0.594604f, 0.545254f };
    for (; k >= 8; k -= 8)
        size /= 2;
    for (; k < 0; k += 8)
        size *= 2;
    return size * eighths[k];
}

#define LOD_STEPS 41
#define LOD_FIRST -4

static void setup(SceGxmTexture *texture, const void *data, SceGxmTextureFilter min, SceGxmTextureMipFilter mip) {
    sceGxmTextureInitSwizzled(texture, data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SIZE, SIZE, LEVELS);
    sceGxmTextureSetMinFilter(texture, min);
    sceGxmTextureSetMagFilter(texture, SCE_GXM_TEXTURE_FILTER_LINEAR);
    sceGxmTextureSetMipFilter(texture, mip);
    sceGxmTextureSetUAddrMode(texture, SCE_GXM_TEXTURE_ADDR_REPEAT);
    sceGxmTextureSetVAddrMode(texture, SCE_GXM_TEXTURE_ADDR_REPEAT);
}

// A render_perspective vertex at pixel (x, y) with clip space w
static render_texture_vertex at(float x, float y, float w, float u, float v) {
    return (render_texture_vertex){ x * w, y * w, w, u, v };
}

int main(void) {
    const int ready = render_init();
    PRINT("set up rendering", ready);
    if (ready < 0)
        test_exit();
    textured = render_texture_program(NULL);

    unsigned int texels = 0;
    for (int size = SIZE; size > 0; size /= 2)
        texels += size * size;
    unsigned int *levels = render_texture_memory(texels * 4);
    unsigned int *content = render_texture_memory(texels * 4);
    if (levels == NULL || content == NULL) {
        PRINT("allocate the textures", -1);
        test_exit();
    }
    fill(levels, level_color);
    fill(content, content_color);

    // Kept until the frame ends, like the textures of a game
    static const SceGxmTextureFilter mins[4] = { SCE_GXM_TEXTURE_FILTER_POINT, SCE_GXM_TEXTURE_FILTER_LINEAR,
                                                 SCE_GXM_TEXTURE_FILTER_MIPMAP_POINT,
                                                 SCE_GXM_TEXTURE_FILTER_MIPMAP_LINEAR };
    static const SceGxmTextureMipFilter mips[2] = { SCE_GXM_TEXTURE_MIP_FILTER_DISABLED,
                                                    SCE_GXM_TEXTURE_MIP_FILTER_ENABLED };
    static SceGxmTexture filtered[8], biased[8], contents[4];
    for (int i = 0; i < 8; i++)
        setup(&filtered[i], levels, mins[i % 4], mips[i / 4]);

    PRINT("begin a frame", render_begin());
    render_clear(0xFF404040);
    for (int i = 0; i < 8; i++)
        for (int k = 0; k < LOD_STEPS; k++) {
            const float size = texel_size(LOD_FIRST + k);
            rect(&filtered[i], 8 + i * 118, 8 + k * ROW, 110, ROW - 2, size, size);
        }
    PRINT("draw each filter", render_end());
    test_capture_display("filters");

    // Linear with the mip filter on, a texel longer down than across, then the other way, the last of
    // each four square
    static const float ratios[4] = { 2, 4, 16, 1 };
    PRINT("begin a frame", render_begin());
    render_clear(0xFF404040);
    for (int i = 0; i < 8; i++)
        for (int k = 0; k < LOD_STEPS; k++) {
            const float size = texel_size(LOD_FIRST + k), ratio = ratios[i % 4];
            const float across = i < 4 ? size : size * ratio, down = i < 4 ? size * ratio : size;
            rect(&filtered[5], 8 + i * 118, 8 + k * ROW, 110, ROW - 2, across, down);
        }
    PRINT("draw anisotropic texels", render_end());
    test_capture_display("anisotropic");

    for (int i = 0; i < 8; i++) {
        setup(&biased[i], levels, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_MIP_FILTER_ENABLED);
        PRINTF(sceGxmTextureSetLodBias(&biased[i], i * 9), "set a LOD bias of %d", i * 9);
    }
    PRINT("begin a frame", render_begin());
    render_clear(0xFF404040);
    for (int i = 0; i < 8; i++)
        for (int k = 0; k < LOD_STEPS; k++) {
            const float size = texel_size(LOD_FIRST + k);
            rect(&biased[i], 8 + i * 118, 8 + k * ROW, 110, ROW - 2, size, size);
        }
    PRINT("draw with each bias", render_end());
    test_capture_display("bias");

    // A floor from w 1 at the bottom to 24 at the top, linear with the mip filter on the left, point
    // with it off on the right
    PRINT("begin a frame", render_begin());
    render_clear(0xFF404040);
    render_set_transform(render_perspective);
    for (int side = 0; side < 2; side++) {
        const SceGxmTexture *texture = side ? &filtered[0] : &filtered[5];
        const float x = 8 + side * 476;
        const render_texture_vertex floor[4] = {
            at(x + 200, 8, 24, 0, 24),
            at(x + 268, 8, 24, 2, 24),
            at(x, 536, 1, 0, 0),
            at(x + 468, 536, 1, 2, 0),
        };
        render_textured(textured, texture, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, floor, 4);
    }
    render_set_transform(NULL);
    PRINT("draw a floor", render_end());
    test_capture_display("perspective");

    // Point and linear, mip filter off and on, at 2, 3, 4 and 8 texels a pixel
    for (int i = 0; i < 4; i++)
        setup(&contents[i], content, (i & 1) ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT,
              mips[i / 2]);
    static const float shrinks[4] = { 2, 3, 4, 8 };
    PRINT("begin a frame", render_begin());
    render_clear(0xFF404040);
    for (int i = 0; i < 4; i++)
        for (int s = 0; s < 4; s++) {
            const float x = 8 + s * 236, y = 8 + i * 134;
            render_textured_rect(textured, &contents[i], x, y, x + 228, y + 128, 0, 0, 228 * shrinks[s] / SIZE,
                                 128 * shrinks[s] / SIZE);
        }
    PRINT("draw the content", render_end());
    test_capture_display("content");

    test_exit();
    return 0;
}
