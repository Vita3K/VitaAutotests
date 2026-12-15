// Texture coordinates: where a Vita samples between the corners of what it draws, for coordinate
// ranges that differ in sign, size and direction, across and down the frame, on slanted planes and
// minified, over several widths and screen positions. Every capture draws the same shapes with a
// different texture, all one texel high:
// - point: a 4096 texel wide texture whose texel holds its index in red and green, which shows the
//   texel each pixel samples
// - linear: the same width, alternating black and white and filtered, which shows the weight between
//   two texels, so with the point capture the coordinate to 1/1048576
// - w8, w16, w64, w256, w12, w100: the alternating texture at those widths, filtered, which shows how
//   a coordinate lands among the 1/64 texel steps of a smaller texture, and on which side the Vita
//   rounds one that falls exactly between two steps
// - w8point: the 8 texel one unfiltered, which shows the texel picked at an exact texel edge
#include "capture.h"
#include "render.h"
#include "test.h"

#define WIDE 4096
#define ROW 5

typedef struct range {
    float from, to;
} range;

static const range ranges[] = {
    { 0, 1 },        { 1, 2 },       { -1, 0 },        { -1, 2 },   { 0, 2 },   { 2, 0 },
    { 1, 0 },        { 0.3f, 0.7f }, { 0, 0.5f },      { 0.5f, 1 }, { 10, 11 }, { -10, -9 },
    { 0, 3 },        { -2, 1 },      { 0.25f, 1.25f }, { 100, 101 },
};
#define RANGE_COUNT (int)(sizeof(ranges) / sizeof(ranges[0]))

// Ranges many texels long for the narrow textures, which a rectangle shows minified
static const range long_ranges[] = {
    { 0, 37 }, { 0, 18.3f }, { -5, 20 }, { 0, 144 }, { 3.7f, 41.1f }, { 0, 72 }, { 50, 0 }, { -0.5f, 30.5f },
};
#define LONG_COUNT (int)(sizeof(long_ranges) / sizeof(long_ranges[0]))

// Where a rectangle starts across or down and how long it is: on and off the tile grid, and between
// pixels
typedef struct span {
    float start, length;
} span;

static const span across[] = { { 32, 144 }, { 200.5f, 144 }, { 371, 256 } };
static const span down[] = { { 8, 144 }, { 170.5f, 256 } };

static SceGxmFragmentProgram *textured;

// A quad as a strip of (x, y, u) corners, the coordinate v staying 0
static void quad(const SceGxmTexture *texture, const float corners[4][3]) {
    render_texture_vertex vertices[4];
    for (int i = 0; i < 4; i++)
        vertices[i] = (render_texture_vertex){ corners[i][0], corners[i][1], 0.5f, corners[i][2], 0 };
    render_textured(textured, texture, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, vertices, 4);
}

static void draw(const SceGxmTexture *texture) {
    // Rows with the coordinate going across, for each range and span, then the long ranges below
    for (int r = 0; r < RANGE_COUNT + LONG_COUNT; r++) {
        const range c = r < RANGE_COUNT ? ranges[r] : long_ranges[r - RANGE_COUNT];
        for (int s = 0; s < 3; s++) {
            const float y = 8 + (r * 3 + s) * ROW, x0 = across[s].start, x1 = x0 + across[s].length;
            const float corners[4][3] = { { x0, y, c.from }, { x1, y, c.to }, { x0, y + ROW - 1, c.from },
                                          { x1, y + ROW - 1, c.to } };
            quad(texture, corners);
        }
    }
    // Columns with the coordinate going down
    for (int r = 0; r < RANGE_COUNT; r++) {
        for (int s = 0; s < 2; s++) {
            const float x = 640 + r * ROW, y0 = down[s].start, y1 = y0 + down[s].length;
            const float corners[4][3] = { { x, y0, ranges[r].from }, { x + ROW - 1, y0, ranges[r].from },
                                          { x, y1, ranges[r].to }, { x + ROW - 1, y1, ranges[r].to } };
            quad(texture, corners);
        }
    }
    // Quads whose coordinate goes across and down at once, split along one diagonal on the left and
    // the other on the right
    for (int r = 0; r < 8; r++) {
        const float y0 = 8 + r * 66.5f, y1 = y0 + 60, d = 0.25f;
        for (int split = 0; split < 2; split++) {
            const float x0 = 728 + split * 112, x1 = x0 + 100;
            const float top_left[3] = { x0, y0, ranges[r].from }, top_right[3] = { x1, y0, ranges[r].to };
            const float bottom_left[3] = { x0, y1, ranges[r].from + d }, bottom_right[3] = { x1, y1, ranges[r].to + d };
            const float *const orders[2][4] = { { top_left, top_right, bottom_left, bottom_right },
                                                { top_right, bottom_right, top_left, bottom_left } };
            float corners[4][3];
            for (int i = 0; i < 4; i++)
                for (int j = 0; j < 3; j++)
                    corners[i][j] = orders[split][i][j];
            quad(texture, corners);
        }
    }
}

static const struct {
    const char *name;
    int width;
    SceGxmTextureFilter filter;
} captures[] = {
    { "point", WIDE, SCE_GXM_TEXTURE_FILTER_POINT }, { "linear", WIDE, SCE_GXM_TEXTURE_FILTER_LINEAR },
    { "w8", 8, SCE_GXM_TEXTURE_FILTER_LINEAR },      { "w16", 16, SCE_GXM_TEXTURE_FILTER_LINEAR },
    { "w64", 64, SCE_GXM_TEXTURE_FILTER_LINEAR },    { "w256", 256, SCE_GXM_TEXTURE_FILTER_LINEAR },
    { "w12", 12, SCE_GXM_TEXTURE_FILTER_LINEAR },    { "w100", 100, SCE_GXM_TEXTURE_FILTER_LINEAR },
    { "w8point", 8, SCE_GXM_TEXTURE_FILTER_POINT },
};
#define CAPTURE_COUNT (int)(sizeof(captures) / sizeof(captures[0]))

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    textured = render_texture_program(NULL);

    unsigned int *index = render_texture_memory(WIDE * 4);
    unsigned int *alternate = render_texture_memory(WIDE * 4);
    if (index == NULL || alternate == NULL) {
        PRINT("allocate the textures", -1);
        test_exit();
    }
    for (int i = 0; i < WIDE; i++) {
        index[i] = 0xFF000000 | (i >> 8) << 8 | (i & 0xFF);
        alternate[i] = (i & 1) ? 0xFFFFFFFF : 0xFF000000;
    }

    // Kept until the frame ends, like the textures of a game
    static SceGxmTexture textures[CAPTURE_COUNT];
    for (int i = 0; i < CAPTURE_COUNT; i++) {
        const unsigned int *data = i == 0 ? index : alternate;
        PRINTF(sceGxmTextureInitLinear(&textures[i], data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, captures[i].width,
                                       1, 0),
               "set up the %s texture", captures[i].name);
        sceGxmTextureSetMinFilter(&textures[i], captures[i].filter);
        sceGxmTextureSetMagFilter(&textures[i], captures[i].filter);
        sceGxmTextureSetUAddrMode(&textures[i], SCE_GXM_TEXTURE_ADDR_REPEAT);
        sceGxmTextureSetVAddrMode(&textures[i], SCE_GXM_TEXTURE_ADDR_REPEAT);
    }

    for (int i = 0; i < CAPTURE_COUNT; i++) {
        PRINT("begin a frame", render_begin());
        render_clear(0xFF404040);
        draw(&textures[i]);
        PRINTF(render_end(), "draw with the %s texture", captures[i].name);
        test_capture_display(captures[i].name);
    }

    test_exit();
    return 0;
}
