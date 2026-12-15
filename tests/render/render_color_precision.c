// Vertex colors: how precisely a Vita interpolates them before rounding to 8 bits, and what that
// depends on. Captures:
// - gradients: the same shallow gradient starting at each pixel of a 32 pixel span and at each 1/16 of
//   a pixel, gradients going down, and slanted triangles at 8 positions in a tile
// - orders: one triangle with its vertices in each order and winding, four triangles around a center
//   as a fan, a list and a strip, the same triangle far from the origin, tiny triangles, and
//   gradients over a few steps of 8 bits near 0, the middle and 1
// - offscreen, far: one triangle over the frame with its vertices 1000 and 100000 pixels off it
// - perspective: gradients whose vertices have different w, across, down and in triangles
// - nearclip: triangles with a vertex behind the eye, which the near plane clips
#include "capture.h"
#include "render.h"
#include "test.h"

static SceGxmFragmentProgram *opaque;

static void triangle(const render_color_vertex *a, const render_color_vertex *b, const render_color_vertex *c) {
    const render_color_vertex vertices[3] = { *a, *b, *c };
    render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLES, vertices, 3);
}

// A quad from (x, y) width by height, its left and right or top and bottom colors as given
static void gradient(float x, float y, float width, float height, unsigned int from, unsigned int to, int down) {
    const render_color_vertex quad[4] = {
        { x, y, 0.5f, from },
        { x + width, y, 0.5f, down ? from : to },
        { x, y + height, 0.5f, down ? to : from },
        { x + width, y + height, 0.5f, to },
    };
    render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, quad, 4);
}

static void draw_gradients(void) {
    // Red up, green down and blue over part of the range, starting at each pixel of a tile, then at
    // each 1/16 of a pixel, 3 rows each
    for (int i = 0; i < 32; i++)
        gradient(8 + i, 4 + i * 4, 600, 3, 0xFF2500FF, 0xFFDBFF00, 0);
    for (int i = 0; i < 16; i++)
        gradient(8 + i / 16.0f, 132 + i * 4, 600, 3, 0xFF2500FF, 0xFFDBFF00, 0);
    // Going down, starting at each pixel of a tile
    for (int i = 0; i < 32; i++)
        gradient(640 + i * 9, 4 + i, 8, 400, 0xFF2500FF, 0xFFDBFF00, 1);
    // Slanted triangles with a color at each corner, at 8 positions in a tile
    for (int i = 0; i < 8; i++) {
        const float x = 8 + i * 77 + i, y = 200 + (i & 3) * 3;
        const render_color_vertex a = { x, y, 0.5f, 0xFF0000FF }, b = { x + 70, y + 40, 0.5f, 0xFF00FF00 },
                                  c = { x + 20, y + 300, 0.5f, 0xFFFF8000 };
        triangle(&a, &b, &c);
    }
}

// The corners of the triangle the orders capture draws in each order, from (x, y)
static void corners(float x, float y, render_color_vertex out[3]) {
    out[0] = (render_color_vertex){ x + 3.3f, y + 1.7f, 0.5f, 0xFF1040F0 };
    out[1] = (render_color_vertex){ x + 101.1f, y + 37.4f, 0.5f, 0xFFE0C010 };
    out[2] = (render_color_vertex){ x + 29.6f, y + 117.9f, 0.5f, 0x8030F080 };
}

static void draw_orders(void) {
    // The triangle with each vertex first, in both windings, 128 pixels apart so each starts at the
    // same place in its tile
    for (int i = 0; i < 6; i++) {
        render_color_vertex v[3];
        corners(8 + i * 128, 8, v);
        const int first = i % 3, step = i < 3 ? 1 : 2;
        triangle(&v[first], &v[(first + step) % 3], &v[(first + 2 * step) % 3]);
    }
    // The same triangle far from the origin, at the same place in its tile
    {
        render_color_vertex v[3];
        corners(8 + 800, 8 + 384, v);
        triangle(&v[0], &v[1], &v[2]);
    }

    // Four triangles around a white center: a fan, a list with the center first, a list with it last,
    // and two strips, 160 pixels apart
    static const float rim_x[5] = { 0, 70, 0, -70, 0 }, rim_y[5] = { -70, 0, 70, 0, -70 };
    static const unsigned int rim_color[5] = { 0xFF0080FF, 0xFF808080, 0xFF0080FF, 0xFF808080, 0xFF0080FF };
    for (int form = 0; form < 3; form++) {
        const float cx = 8 + 70 + form * 160, cy = 150 + 70;
        const render_color_vertex center = { cx, cy, 0.5f, 0xFFFFFFFF };
        render_color_vertex rim[5];
        for (int i = 0; i < 5; i++)
            rim[i] = (render_color_vertex){ cx + rim_x[i], cy + rim_y[i], 0.5f, rim_color[i] };
        if (form == 0) {
            render_color_vertex fan[6] = { center, rim[0], rim[1], rim[2], rim[3], rim[4] };
            render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLE_FAN, fan, 6);
        } else {
            for (int i = 0; i < 4; i++) {
                if (form == 1)
                    triangle(&center, &rim[i], &rim[i + 1]);
                else
                    triangle(&rim[i], &rim[i + 1], &center);
            }
        }
    }
    {
        // The same four triangles as two strips of two, from the top around to the left and from the
        // bottom around to the right
        const float cx = 8 + 70 + 3 * 160, cy = 150 + 70;
        const render_color_vertex center = { cx, cy, 0.5f, 0xFFFFFFFF };
        render_color_vertex rim[5];
        for (int i = 0; i < 5; i++)
            rim[i] = (render_color_vertex){ cx + rim_x[i], cy + rim_y[i], 0.5f, rim_color[i] };
        const render_color_vertex strips[2][4] = { { rim[0], rim[1], center, rim[2] },
                                                   { rim[2], rim[3], center, rim[4] } };
        for (int i = 0; i < 2; i++)
            render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, strips[i], 4);
    }
    // A few steps of 8 bits over 600 pixels, near 0, around the middle and near 1, and in alpha
    static const unsigned int ends[5][2] = {
        { 0xFF000000, 0xFF101010 }, { 0xFF7C7C7C, 0xFF848484 }, { 0xFFF0F0F0, 0xFFFFFFFF },
        { 0x00FFFFFF, 0x10FFFFFF }, { 0xFF000000, 0xFF010101 },
    };
    for (int i = 0; i < 5; i++)
        gradient(8, 300 + i * 12, 600, 10, ends[i][0], ends[i][1], 0);

    // Tiny triangles at each 1/8 of a pixel
    for (int i = 0; i < 32; i++) {
        const float x = 8 + i * 6 + (i & 7) / 8.0f, y = 370 + (i >> 3) * 6 + (i & 7) / 8.0f;
        const render_color_vertex a = { x, y, 0.5f, 0xFF0000FF }, b = { x + 4.3f, y + 0.6f, 0.5f, 0xFF00FF00 },
                                  c = { x + 1.2f, y + 4.1f, 0.5f, 0xFFFF0000 };
        triangle(&a, &b, &c);
    }
    // Long slivers a pixel or less across
    for (int i = 0; i < 8; i++) {
        const float x = 220 + i * 12, y = 370;
        const render_color_vertex a = { x, y, 0.5f, 0xFF0000FF }, b = { x + 0.6f + i * 0.2f, y, 0.5f, 0xFF00FF00 },
                                  c = { x + 5, y + 160, 0.5f, 0xFFFF0000 };
        triangle(&a, &b, &c);
    }
}

// One triangle covering the frame, its corners reach pixels off it
static void draw_offscreen(float reach) {
    const render_color_vertex a = { -reach, -reach, 0.5f, 0xFF0000FF },
                              b = { RENDER_WIDTH + reach, -reach * 0.5f, 0.5f, 0xFF00FF00 },
                              c = { RENDER_WIDTH * 0.3f, RENDER_HEIGHT + reach, 0.5f, 0xFFFF0000 };
    triangle(&a, &b, &c);
}

// A vertex at pixel (x, y) with clip space w, for render_perspective
static render_color_vertex at(float x, float y, float w, unsigned int color) {
    return (render_color_vertex){ x * w, y * w, w, color };
}

static void draw_perspective(void) {
    render_set_transform(render_perspective);
    // Across: w from the left to the right edge
    static const float w_pairs[6][2] = { { 1, 2 }, { 1, 4 }, { 1, 16 }, { 0.25f, 1 }, { 3, 1 }, { 0.01f, 0.02f } };
    for (int i = 0; i < 6; i++) {
        const float y = 8 + i * 30, w0 = w_pairs[i][0], w1 = w_pairs[i][1];
        const render_color_vertex quad[4] = {
            at(8, y, w0, 0xFF0000FF), at(608, y, w1, 0xFF00FF00), at(8, y + 26, w0, 0xFF0000FF),
            at(608, y + 26, w1, 0xFF00FF00),
        };
        render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, quad, 4);
    }
    // Down
    for (int i = 0; i < 6; i++) {
        const float x = 640 + i * 50, w0 = w_pairs[i][0], w1 = w_pairs[i][1];
        const render_color_vertex quad[4] = {
            at(x, 8, w0, 0xFFFF0000), at(x + 46, 8, w0, 0xFFFF0000), at(x, 520, w1, 0xFF00FFFF),
            at(x + 46, 520, w1, 0xFF00FFFF),
        };
        render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, quad, 4);
    }
    // The triangle of the orders capture with a w for each vertex, in each order, and a quad whose
    // corners all differ in w, split both ways
    static const float ws[3] = { 1, 3.5f, 0.6f };
    for (int i = 0; i < 6; i++) {
        render_color_vertex v[3];
        corners(8 + (i % 3) * 200, 200 + (i / 3) * 130, v);
        for (int k = 0; k < 3; k++)
            v[k] = at(v[k].x, v[k].y, ws[k], v[k].color);
        const int first = i % 3, step = i < 3 ? 1 : 2;
        triangle(&v[first], &v[(first + step) % 3], &v[(first + 2 * step) % 3]);
    }
    for (int split = 0; split < 2; split++) {
        const float x = 8 + split * 300, y = 470;
        const render_color_vertex tl = at(x, y, 1, 0xFF0000FF), tr = at(x + 280, y, 2, 0xFF00FF00),
                                  bl = at(x, y + 66, 5, 0xFFFF0000), br = at(x + 280, y + 66, 0.5f, 0xFFFFFFFF);
        const render_color_vertex quad[2][4] = { { tl, tr, bl, br }, { tr, br, tl, bl } };
        render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, quad[split], 4);
    }
    render_set_transform(NULL);
}

static void draw_nearclip(void) {
    render_set_transform(render_perspective);
    // Triangles with one or two vertices behind the eye, w below 0, in their own corner of the frame
    // as far as the clip lets them
    const render_color_vertex one[3] = { at(100, 100, 1, 0xFF0000FF), at(400, 120, 1, 0xFF00FF00),
                                         at(250, 260, -0.5f, 0xFFFF0000) };
    render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLES, one, 3);
    const render_color_vertex two[3] = { at(700, 300, 1, 0xFF0000FF), at(800, 500, -2, 0xFF00FF00),
                                         at(900, 350, -0.1f, 0xFFFF0000) };
    render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLES, two, 3);
    render_set_transform(NULL);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    opaque = render_color_program(NULL);

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    draw_gradients();
    PRINT("draw the gradients", render_end());
    test_capture_display("gradients");

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    draw_orders();
    PRINT("draw in each order", render_end());
    test_capture_display("orders");

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    draw_offscreen(1000);
    PRINT("draw from 1000 pixels off the frame", render_end());
    test_capture_display("offscreen");

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    draw_offscreen(100000);
    PRINT("draw from 100000 pixels off the frame", render_end());
    test_capture_display("far");

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    draw_perspective();
    PRINT("draw in perspective", render_end());
    test_capture_display("perspective");

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    draw_nearclip();
    PRINT("draw across the near plane", render_end());
    test_capture_display("nearclip");

    test_exit();
    return 0;
}
