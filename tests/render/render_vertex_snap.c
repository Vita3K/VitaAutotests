// Where a Vita puts a vertex between pixels and which pixel centers an edge covers: edges moved across
// a pixel center in steps of 1/256 and 1/4096 of a pixel, on each side of a rectangle, slanted, far
// from the origin, and edges through pixel centers in each orientation. Captures:
// - edges: drawn with the viewport covering the frame
// - offset: the same with the viewport moved 0.3 pixels right and 0.7 down
// - scaled: the same with the viewport 1/1024 smaller around the center of the frame
// - clip: rectangles drawn with region clips of each mode, on and off the tile grid
#include "capture.h"
#include "render.h"
#include "test.h"

#define STEPS 33

static SceGxmFragmentProgram *opaque;

static void quad(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, unsigned int color) {
    const render_color_vertex vertices[4] = {
        { x0, y0, 0.5f, color },
        { x1, y1, 0.5f, color },
        { x2, y2, 0.5f, color },
        { x3, y3, 0.5f, color },
    };
    render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, vertices, 4);
}

static void triangle(float x0, float y0, float x1, float y1, float x2, float y2, unsigned int color) {
    const render_color_vertex vertices[3] = {
        { x0, y0, 0.5f, color },
        { x1, y1, 0.5f, color },
        { x2, y2, 0.5f, color },
    };
    render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLES, vertices, 3);
}

// How far the edge of step k is from a pixel center, in steps of 1 / unit
static float offset(int k, float unit) {
    return (k - STEPS / 2) / unit;
}

static void draw_edges(void) {
    // Left edges across the center of column x, a row for each step: 1/256 at 40, 1/4096 at 72, and
    // 1/256 again far right at 904. Then right edges: 1/256 at 110 and 1/4096 at 142.
    static const struct {
        float x, unit;
        int right;
    } columns[] = { { 40, 256, 0 }, { 72, 4096, 0 }, { 904, 256, 0 }, { 110, 256, 1 }, { 142, 4096, 1 } };
    for (int c = 0; c < 5; c++) {
        for (int k = 0; k < STEPS; k++) {
            const float edge = columns[c].x + 0.5f + offset(k, columns[c].unit), y = 8 + k * 4;
            if (columns[c].right)
                quad(columns[c].x - 6, y, edge, y, columns[c].x - 6, y + 3, edge, y + 3, 0xFFFFFFFF);
            else
                quad(edge, y, columns[c].x + 6, y, edge, y + 3, columns[c].x + 6, y + 3, 0xFFFFFFFF);
        }
    }
    // The same left and right edges slanting half a pixel over the 3 rows
    for (int c = 0; c < 5; c++) {
        for (int k = 0; k < STEPS; k++) {
            const float edge = columns[c].x + 0.5f + offset(k, columns[c].unit), y = 150 + k * 4;
            if (columns[c].right)
                quad(columns[c].x - 6, y, edge, y, columns[c].x - 6, y + 3, edge + 0.5f, y + 3, 0xFF00FFFF);
            else
                quad(edge, y, columns[c].x + 6, y, edge + 0.5f, y + 3, columns[c].x + 6, y + 3, 0xFF00FFFF);
        }
    }
    // Top edges across the center of row y, a column for each step: 1/256 at 8, 1/4096 at 20, 1/256
    // far down at 520. Then bottom edges: 1/256 at 40 and 1/4096 at 52.
    static const struct {
        float y, unit;
        int bottom;
    } rows[] = { { 8, 256, 0 }, { 20, 4096, 0 }, { 520, 256, 0 }, { 40, 256, 1 }, { 52, 4096, 1 } };
    for (int r = 0; r < 5; r++) {
        for (int k = 0; k < STEPS; k++) {
            const float edge = rows[r].y + 0.5f + offset(k, rows[r].unit), x = 200 + k * 4;
            if (rows[r].bottom)
                quad(x, rows[r].y - 6, x + 3, rows[r].y - 6, x, edge, x + 3, edge, 0xFF0000FF);
            else
                quad(x, edge, x + 3, edge, x, rows[r].y + 6, x + 3, rows[r].y + 6, 0xFF0000FF);
        }
    }
    // Triangles with an edge through pixel centers, two of them down for each one across, moved by
    // -1/256, -1/4096, 0, 1/4096 and 1/256: the edge on the right and on the left, in both windings
    static const float moves[5] = { -1 / 256.0f, -1 / 4096.0f, 0, 1 / 4096.0f, 1 / 256.0f };
    for (int o = 0; o < 4; o++) {
        for (int m = 0; m < 5; m++) {
            const float x = 220 + m * 60 + 0.5f + moves[m], y = 200 + o * 80 + 0.5f;
            const float far_x = o < 2 ? x - 30 : x + 50, far_y = o < 2 ? y + 66 : y - 6;
            if (o % 2)
                triangle(x, y, x + 20, y + 40, far_x, far_y, 0xFF00FF00);
            else
                triangle(x + 20, y + 40, x, y, far_x, far_y, 0xFF00FF00);
        }
    }
}

static void draw_clips(void) {
    // A gray panel, then a red rectangle over it with the region clip of each panel
    static const struct {
        SceGxmRegionClipMode mode;
        unsigned int x0, y0, x1, y1;
    } panels[] = {
        { SCE_GXM_REGION_CLIP_OUTSIDE, 37, 41, 170, 133 }, { SCE_GXM_REGION_CLIP_INSIDE, 37, 41, 170, 133 },
        { SCE_GXM_REGION_CLIP_ALL, 37, 41, 170, 133 },     { SCE_GXM_REGION_CLIP_OUTSIDE, 32, 32, 63, 95 },
        { SCE_GXM_REGION_CLIP_INSIDE, 32, 32, 63, 95 },    { SCE_GXM_REGION_CLIP_INSIDE, 100, 100, 100, 100 },
    };
    for (int i = 0; i < 6; i++) {
        const unsigned int px = 8 + (i % 3) * 312, py = 8 + (i / 3) * 272;
        render_rect(opaque, px, py, px + 300, py + 260, 0.5f, 0xFF808080);
        sceGxmSetRegionClip(render_context, panels[i].mode, px + panels[i].x0, py + panels[i].y0, px + panels[i].x1,
                            py + panels[i].y1);
        render_rect(opaque, px, py, px + 300, py + 260, 0.5f, 0xFF0000FF);
        sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_NONE, 0, 0, RENDER_WIDTH - 1, RENDER_HEIGHT - 1);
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
    draw_edges();
    PRINT("draw the edges", render_end());
    test_capture_display("edges");

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    sceGxmSetViewport(render_context, RENDER_WIDTH / 2.0f + 0.3f, RENDER_WIDTH / 2.0f, RENDER_HEIGHT / 2.0f + 0.7f,
                      -RENDER_HEIGHT / 2.0f, 0.0f, 1.0f);
    draw_edges();
    PRINT("draw the edges with the viewport moved", render_end());
    test_capture_display("offset");

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    const float shrink = 1 - 1 / 1024.0f;
    sceGxmSetViewport(render_context, RENDER_WIDTH / 2.0f, RENDER_WIDTH / 2.0f * shrink, RENDER_HEIGHT / 2.0f,
                      -RENDER_HEIGHT / 2.0f * shrink, 0.0f, 1.0f);
    draw_edges();
    PRINT("draw the edges with the viewport scaled", render_end());
    test_capture_display("scaled");

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    draw_clips();
    PRINT("draw with region clips", render_end());
    test_capture_display("clip");

    test_exit();
    return 0;
}
