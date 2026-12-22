// Clipping: what a Vita draws of a triangle that reaches far off the frame, where it cuts the triangle
// by the planes around the frame and interpolates along the cuts. Each capture draws 9 triangles, each
// through a viewport of its own that shrinks the frame to a cell, which shows that the planes follow
// the viewport: nothing is drawn past 1.5 times the viewport from its center. The color of every pixel
// depends on which planes cut the triangle, in which order, and how it is split afterwards. Captures:
// - flat: triangles past one, two, three and all four planes, every vertex with a w of 1
// - perspective: the same triangles with a w for each vertex
// - behind: triangles with one or two vertices behind the eye, some of them past the planes too
// - offset: the triangles of flat through viewports that are off their center and flipped
#include "capture.h"
#include "render.h"
#include "test.h"

#define RED 0xFF0000FF
#define GREEN 0xFF00FF00
#define BLUE 0xFFFF0000
#define COLUMNS 3
#define ROWS 3
#define CELL_W (RENDER_WIDTH / COLUMNS)
#define CELL_H (RENDER_HEIGHT / ROWS)
// How much smaller than the frame a viewport is, so that 1.5 times it stays in its cell
#define SHRINK 5.0f

typedef struct corner {
    float x, y, w;
} corner;

// Triangles in pixels of the frame, which a viewport then shrinks. The planes are 240 pixels left and right of the
// frame and 136 above and below it.
static const corner flat[COLUMNS * ROWS][3] = {
    // In the frame, and past the right plane only
    { { 100, 80, 1 }, { 860, 200, 1 }, { 300, 500, 1 } },
    { { 100, 80, 1 }, { 1900, 272, 1 }, { 300, 500, 1 } },
    // Past the top and the right
    { { 480, -700, 1 }, { 1700, 400, 1 }, { 100, 500, 1 } },
    // Past the bottom and the left, and past a corner with one vertex
    { { 480, 1300, 1 }, { -900, 100, 1 }, { 800, 60, 1 } },
    { { 1800, -900, 1 }, { 200, 100, 1 }, { 700, 480, 1 } },
    // Past the top, the right and the bottom, and past the top, the bottom and the left
    { { 2200, -800, 1 }, { 2000, 1500, 1 }, { 100, 272, 1 } },
    { { -1500, -700, 1 }, { 860, 272, 1 }, { -1300, 1400, 1 } },
    // Past the right, the bottom and the left
    { { 3000, 900, 1 }, { 480, 100, 1 }, { -2500, 1100, 1 } },
    // Past all four
    { { -3000, -2500, 1 }, { 4000, -1200, 1 }, { 480, 3500, 1 } },
};

// A w for each vertex of each triangle of flat
static const float ws[COLUMNS * ROWS][3] = {
    { 1, 2, 0.5f },     { 0.5f, 3, 1 }, { 2, 1, 4 },     { 1, 0.25f, 2 }, { 3, 1, 1.5f },
    { 0.5f, 0.75f, 2 }, { 4, 1, 0.5f }, { 1.25f, 2, 3 }, { 2, 0.5f, 1 },
};

// One or two vertices behind the eye, w below 0, which leaves the other side of the vertex in front
static const corner behind[COLUMNS * ROWS][3] = {
    { { 100, 100, 1 }, { 860, 120, 1 }, { 480, 500, -0.5f } },
    { { 100, 100, 1 }, { 860, 120, -1 }, { 480, 500, -0.25f } },
    { { 200, 272, 2 }, { 700, 100, 0.5f }, { 700, 450, -3 } },
    // Past the planes with the vertices in front too
    { { -900, 100, 1 }, { 1900, 150, 1 }, { 480, 400, -1 } },
    { { 480, -800, 1 }, { 1700, 600, -0.5f }, { -600, 700, 2 } },
    { { 2500, 272, 0.5f }, { 480, 2000, -2 }, { 300, 200, 1 } },
    // Behind the eye and far to a side
    { { 480, 272, 1 }, { 5000, 300, -0.1f }, { 600, 500, 1 } },
    { { 100, 500, 1 }, { 860, 500, 1 }, { 480, -4000, -4 } },
    { { -2000, -2000, -1 }, { 3000, -1500, 1 }, { 480, 3000, 1 } },
};

static SceGxmFragmentProgram *opaque;

// The viewport of cell i, the frame shrunk around the center of the cell, moved by (dx, dy) and flipped across or
// down for a negative scale
static void cell_viewport(int i, float dx, float dy, float flip_x, float flip_y) {
    const float cx = (i % COLUMNS) * CELL_W + CELL_W / 2.0f + dx, cy = (i / COLUMNS) * CELL_H + CELL_H / 2.0f + dy;
    sceGxmSetViewport(render_context, cx, flip_x * RENDER_WIDTH / 2.0f / SHRINK, cy,
                      -flip_y * RENDER_HEIGHT / 2.0f / SHRINK, 0.0f, 1.0f);
}

static void triangle(const corner *corners, const float *w) {
    static const unsigned int colors[3] = { RED, GREEN, BLUE };
    render_color_vertex vertices[3];
    for (int k = 0; k < 3; k++) {
        const float vertex_w = w ? w[k] : corners[k].w;
        vertices[k] = (render_color_vertex){ corners[k].x * vertex_w, corners[k].y * vertex_w, vertex_w, colors[k] };
    }
    render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLES, vertices, 3);
}

static void full_viewport(void) {
    sceGxmSetViewport(render_context, RENDER_WIDTH / 2.0f, RENDER_WIDTH / 2.0f, RENDER_HEIGHT / 2.0f,
                      -RENDER_HEIGHT / 2.0f, 0.0f, 1.0f);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    opaque = render_color_program(NULL);

    static const char *const names[4] = { "flat", "perspective", "behind", "offset" };
    for (int capture = 0; capture < 4; capture++) {
        PRINT("begin a frame", render_begin());
        render_clear(0xFF000000);
        // Every vertex is (x * w, y * w, w), which the matrix takes to the pixel (x, y)
        render_set_transform(render_perspective);
        for (int i = 0; i < COLUMNS * ROWS; i++) {
            if (capture == 3) {
                // Off the center of the cell by parts of a pixel, and flipped
                cell_viewport(i, (i % 3) * 7.25f - 6, (i / 3) * 3.5f - 4, i % 2 ? -1 : 1, i >= 4 ? -1 : 1);
            } else {
                cell_viewport(i, 0, 0, 1, 1);
            }
            triangle(capture == 2 ? behind[i] : flat[i], capture == 1 ? ws[i] : NULL);
        }
        full_viewport();
        render_set_transform(NULL);
        PRINTF(render_end(), "draw the %s triangles", names[capture]);
        test_capture_display(names[capture]);
    }

    test_exit();
    return 0;
}
