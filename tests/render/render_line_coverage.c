// Lines: which pixels a Vita covers for lines that start at each 1/16 of a pixel, at a few slopes
// close to flat and close to upright, drawn from either end. A capture for each width, 1, 2, 3 and 8
// pixels, with each line apart from the others, so where its steps fall shows how the Vita places a
// line between pixels. The shapes capture has short lines and lines ending exactly on pixel centers
// and corners, lines in 32 directions, and lines whose color changes along them. It has no triangles
// drawn as lines: a Vita draws their first edge on some runs and not on others.
#include "capture.h"
#include "render.h"
#include "test.h"

#define RED 0xFF0000FF
#define GREEN 0xFF00FF00
#define FLAT_LENGTH 200
#define STEEP_LENGTH 180
#define STEEP_TOP 344

static const unsigned int widths[] = { 1, 2, 3, 8 };
// How far nearly flat lines go down over FLAT_LENGTH pixels across, and how far nearly upright ones
// go across over STEEP_LENGTH pixels down
static const float rises[] = { 1, 3, 7.5f };
static const float runs[] = { 1, 5, 17.25f };

static SceGxmFragmentProgram *opaque;

static void colored_line(float x0, float y0, float x1, float y1, unsigned int from, unsigned int to) {
    const render_color_vertex vertices[2] = {
        { x0, y0, 0.5f, from },
        { x1, y1, 0.5f, to },
    };
    render_colored(opaque, SCE_GXM_PRIMITIVE_LINES, vertices, 2);
}

static void line(float x0, float y0, float x1, float y1, unsigned int color) {
    colored_line(x0, y0, x1, y1, color, color);
}

static void set_width(unsigned int width) {
    sceGxmSetFrontPointLineWidth(render_context, width);
    sceGxmSetBackPointLineWidth(render_context, width);
}

static void draw_shapes(void) {
    // Short lines from a pixel center, a pixel corner and between them, 0 to 7 pixels long across,
    // down and diagonally, 1 and 3 pixels wide
    static const float starts[3] = { 0.5f, 0, 0.25f };
    static const float directions[3][2] = { { 1, 0 }, { 0, 1 }, { 1, 1 } };
    for (int w = 0; w < 2; w++) {
        set_width(w ? 3 : 1);
        for (int s = 0; s < 3; s++) {
            for (int d = 0; d < 3; d++) {
                for (int length = 0; length < 8; length++) {
                    const float x = 8 + length * 14 + starts[s], y = 8 + (w * 9 + s * 3 + d) * 14 + starts[s];
                    line(x, y, x + directions[d][0] * length, y + directions[d][1] * length, RED);
                }
            }
        }
    }
    // 32 directions from a center between pixels, 1 and 2 pixels wide, 64 pixels long
    static const float ends[32][2] = {
        { 64, 0 }, { 62.77f, 12.49f }, { 59.13f, 24.49f }, { 53.21f, 35.56f },
        { 45.25f, 45.25f }, { 35.56f, 53.21f }, { 24.49f, 59.13f }, { 12.49f, 62.77f },
        { 0, 64 }, { -12.49f, 62.77f }, { -24.49f, 59.13f }, { -35.56f, 53.21f },
        { -45.25f, 45.25f }, { -53.21f, 35.56f }, { -59.13f, 24.49f }, { -62.77f, 12.49f },
        { -64, 0 }, { -62.77f, -12.49f }, { -59.13f, -24.49f }, { -53.21f, -35.56f },
        { -45.25f, -45.25f }, { -35.56f, -53.21f }, { -24.49f, -59.13f }, { -12.49f, -62.77f },
        { 0, -64 }, { 12.49f, -62.77f }, { 24.49f, -59.13f }, { 35.56f, -53.21f },
        { 45.25f, -45.25f }, { 53.21f, -35.56f }, { 59.13f, -24.49f }, { 62.77f, -12.49f },
    };
    for (int w = 0; w < 2; w++) {
        set_width(w + 1);
        const float cx = 260.3f + w * 140, cy = 90.7f;
        for (int i = 0; i < 32; i++)
            line(cx, cy, cx + ends[i][0], cy + ends[i][1], GREEN);
    }
    // Colors along lines, red to blue and black to white across 600 pixels and green to red down, 1 and
    // 3 pixels wide
    for (int w = 0; w < 2; w++) {
        set_width(w ? 3 : 1);
        colored_line(8, 280 + w * 10, 608, 283 + w * 10, 0xFF0000FF, 0xFFFF0000);
        colored_line(8, 310 + w * 10, 608, 310 + w * 10, 0xFF000000, 0xFFFFFFFF);
        colored_line(640 + w * 10, 8, 642 + w * 10, 528, 0xFF00FF00, 0xFF0000FF);
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    opaque = render_color_program(NULL);

    for (int w = 0; w < 4; w++) {
        PRINT("begin a frame", render_begin());
        render_clear(0xFF000000);
        sceGxmSetFrontPolygonMode(render_context, SCE_GXM_POLYGON_MODE_LINE);
        sceGxmSetBackPolygonMode(render_context, SCE_GXM_POLYGON_MODE_LINE);
        set_width(widths[w]);

        // A column of nearly flat lines for each rise, the line at k starting k/16 of a pixel right and
        // down of a whole pixel
        for (int r = 0; r < 3; r++) {
            const float left = 8 + r * (FLAT_LENGTH + 8);
            const float pitch = (int)rises[r] + 1 + widths[w] + 4;
            for (int k = 0; k < 16; k++) {
                const float x = left + k / 16.0f, y = 8 + k * pitch + k / 16.0f;
                line(x, y, x + FLAT_LENGTH, y + rises[r], RED);
            }
        }
        // The column for the middle rise again, each line drawn from its end to its start
        {
            const float pitch = (int)rises[1] + 1 + widths[w] + 4;
            for (int k = 0; k < 16; k++) {
                const float x = 720 + k / 16.0f, y = 8 + k * pitch + k / 16.0f;
                line(x + FLAT_LENGTH, y + rises[1], x, y, RED);
            }
        }
        // A row of nearly upright lines for each run below them, starting at each 1/8 of a pixel
        float left = 8;
        for (int r = 0; r < 3; r++) {
            const float pitch = (int)runs[r] + 1 + widths[w] + 4;
            for (int k = 0; k < 8; k++) {
                const float x = left + k * pitch + k / 8.0f, y = STEEP_TOP + k / 8.0f;
                line(x, y, x + runs[r], y + STEEP_LENGTH, GREEN);
            }
            left += 8 * pitch + 8;
        }
        // The row for the middle run again, each line drawn from its end to its start
        {
            const float pitch = (int)runs[1] + 1 + widths[w] + 4;
            for (int k = 0; k < 8; k++) {
                const float x = 560 + k * pitch + k / 8.0f, y = STEEP_TOP + k / 8.0f;
                line(x + runs[1], y + STEEP_LENGTH, x, y, GREEN);
            }
        }

        sceGxmSetFrontPolygonMode(render_context, SCE_GXM_POLYGON_MODE_TRIANGLE_FILL);
        sceGxmSetBackPolygonMode(render_context, SCE_GXM_POLYGON_MODE_TRIANGLE_FILL);
        PRINTF(render_end(), "draw the lines %u pixels wide", widths[w]);
        char name[16];
        sceClibSnprintf(name, sizeof(name), "width%u", widths[w]);
        test_capture_display(name);
    }

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    sceGxmSetFrontPolygonMode(render_context, SCE_GXM_POLYGON_MODE_LINE);
    sceGxmSetBackPolygonMode(render_context, SCE_GXM_POLYGON_MODE_LINE);
    draw_shapes();
    sceGxmSetFrontPolygonMode(render_context, SCE_GXM_POLYGON_MODE_TRIANGLE_FILL);
    sceGxmSetBackPolygonMode(render_context, SCE_GXM_POLYGON_MODE_TRIANGLE_FILL);
    PRINT("draw the shapes", render_end());
    test_capture_display("shapes");

    test_exit();
    return 0;
}
