// Triangles in the mode that draws their corners as points: which pixels a Vita covers for each corner
// of a list, a strip and a fan, at each width the point and line width sets, with a color for each
// corner, wound both ways, with a corner off the frame, and with corners half way between two pixels
// across, down, or both. One capture, corners, a row for each width.
// Point primitives are left out: the shaders here write no point size, and a Vita then gives the
// points of one draw sizes that differ.
#include "capture.h"
#include "render.h"
#include "test.h"

#define RED 0xFF0000FF
#define GREEN 0xFF00FF00
#define BLUE 0xFFFF0000
#define WHITE 0xFFFFFFFF

static const unsigned int widths[] = { 1, 2, 3, 4, 8, 16 };
#define WIDTH_COUNT (int)(sizeof(widths) / sizeof(widths[0]))

static SceGxmFragmentProgram *opaque;

static void set_width(unsigned int width) {
    sceGxmSetFrontPointLineWidth(render_context, width);
    sceGxmSetBackPointLineWidth(render_context, width);
}

static void set_mode(SceGxmPolygonMode mode) {
    sceGxmSetFrontPolygonMode(render_context, mode);
    sceGxmSetBackPolygonMode(render_context, mode);
}

static void draw_corners(void) {
    set_mode(SCE_GXM_POLYGON_MODE_TRIANGLE_POINT);
    for (int w = 0; w < WIDTH_COUNT; w++) {
        set_width(widths[w]);
        const float x = 20.5f, y = 20.25f + w * 85;
        const render_color_vertex list[6] = {
            { x, y, 0.5f, RED },
            { x + 60, y + 5, 0.5f, GREEN },
            { x + 20, y + 50, 0.5f, BLUE },
            { x + 100.5f, y, 0.5f, WHITE },
            { x + 160, y + 50, 0.5f, WHITE },
            { x + 110, y + 60.5f, 0.5f, WHITE },
        };
        render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLES, list, 6);
        render_color_vertex strip[8];
        for (int i = 0; i < 8; i++)
            strip[i] = (render_color_vertex){ x + 220 + i * 30.25f, y + (i % 2) * 50, 0.5f, i % 2 ? GREEN : RED };
        render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, strip, 8);
        const render_color_vertex fan[6] = {
            { x + 560, y + 30, 0.5f, WHITE }, { x + 520, y, 0.5f, RED },      { x + 600, y + 2, 0.5f, GREEN },
            { x + 620, y + 40, 0.5f, BLUE },  { x + 570, y + 65, 0.5f, RED }, { x + 515, y + 45, 0.5f, GREEN },
        };
        render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLE_FAN, fan, 6);
        // Corners half way between two rows of pixels, or two columns, or both: for the widths that are even (a
        // corner on the center of a pixel) and for those that are odd (a corner on the edge of one)
        const render_color_vertex between[6] = {
            { x + 650.75f, y + 10.25f, 0.5f, RED },   { x + 690.75f, y + 30.75f, 0.5f, GREEN },
            { x + 670, y + 50.25f, 0.5f, BLUE },      { x + 655.5f, y + 65.75f, 0.5f, WHITE },
            { x + 632.75f, y + 62.25f, 0.5f, RED },   { x + 640.75f, y + 40.75f, 0.5f, GREEN },
        };
        render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLES, between, 6);
        // Wound the other way, and with a corner off the frame
        const render_color_vertex other[6] = {
            { x + 700, y, 0.5f, RED },
            { x + 720, y + 50, 0.5f, BLUE },
            { x + 760, y + 5, 0.5f, GREEN },
            { x + 860, y + 10, 0.5f, WHITE },
            { RENDER_WIDTH + 40, y + 30, 0.5f, WHITE },
            { x + 880, y + 60, 0.5f, WHITE },
        };
        render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLES, other, 6);
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    opaque = render_color_program(NULL);

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    draw_corners();
    set_mode(SCE_GXM_POLYGON_MODE_TRIANGLE_FILL);
    PRINT("draw the corners of triangles", render_end());
    test_capture_display("corners");

    test_exit();
    return 0;
}
