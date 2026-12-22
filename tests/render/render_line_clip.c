// Lines beyond the frame, and what lines write besides color. render_line_coverage has lines inside
// the frame only, with the depth and stencil left alone. Captures:
// - offscreen: lines 1 and 4 pixels wide whose ends are far off the frame, a few pixels to 100000, with
//   a color for each end, which shows where the Vita cuts a line and how it interpolates along it
// - behind: lines with an end behind the eye, and lines with a w for each end
// - viewport: lines through a viewport smaller than the frame, which reach past it
// - stencil: lines that replace the stencil, then the frame filled where the stencil took their value
// - depth: lines that write a depth, then the frame filled where a depth test finds it
#include "capture.h"
#include "render.h"
#include "test.h"

#define RED 0xFF0000FF
#define GREEN 0xFF00FF00
#define BLUE 0xFFFF0000
#define WHITE 0xFFFFFFFF

static SceGxmFragmentProgram *opaque, *no_color;

static void set_width(unsigned int width) {
    sceGxmSetFrontPointLineWidth(render_context, width);
    sceGxmSetBackPointLineWidth(render_context, width);
}

static void set_lines(int lines) {
    const SceGxmPolygonMode mode = lines ? SCE_GXM_POLYGON_MODE_LINE : SCE_GXM_POLYGON_MODE_TRIANGLE_FILL;
    sceGxmSetFrontPolygonMode(render_context, mode);
    sceGxmSetBackPolygonMode(render_context, mode);
}

// A line between two pixels with a clip space w for each end, as (x * w, y * w, w) for render_perspective
static void line_w(float x0, float y0, float w0, float x1, float y1, float w1, unsigned int from, unsigned int to) {
    const render_color_vertex vertices[2] = { { x0 * w0, y0 * w0, w0, from }, { x1 * w1, y1 * w1, w1, to } };
    render_colored(opaque, SCE_GXM_PRIMITIVE_LINES, vertices, 2);
}

static void line(SceGxmFragmentProgram *program, float x0, float y0, float x1, float y1, float z, unsigned int from,
                 unsigned int to) {
    const render_color_vertex vertices[2] = { { x0, y0, z, from }, { x1, y1, z, to } };
    render_colored(program, SCE_GXM_PRIMITIVE_LINES, vertices, 2);
}

// Lines from inside the frame to reach pixels past each side and corner of it, and lines with both ends past it
static void draw_offscreen(void) {
    static const float reaches[8] = { 4, 100, 239, 241, 600, 3000, 30000, 100000 };
    for (int w = 0; w < 2; w++) {
        set_width(w ? 4 : 1);
        for (int r = 0; r < 8; r++) {
            const float reach = reaches[r], shift = r * 12.0f + w * 100;
            // To the right and to the left, slightly down
            line(opaque, 500 + shift, 20 + shift, RENDER_WIDTH + reach, 30 + shift, 0.5f, RED, GREEN);
            line(opaque, 460 - shift, 300 + shift, -reach, 310 + shift, 0.5f, RED, GREEN);
            // Up and down, slightly across
            line(opaque, 20 + shift, 200, 28 + shift, -reach, 0.5f, BLUE, WHITE);
            line(opaque, 700 + shift, 300, 708 + shift, RENDER_HEIGHT + reach, 0.5f, BLUE, WHITE);
            // Past a corner, and from past one side to past another
            line(opaque, 600 + shift, 250, RENDER_WIDTH + reach, RENDER_HEIGHT + reach * 0.7f, 0.5f, GREEN, BLUE);
            line(opaque, -reach, 150 + shift, 200 + shift, -reach, 0.5f, RED, WHITE);
        }
    }
    // Across the whole frame from far left to far right, and down it
    set_width(1);
    line(opaque, -50000, 250.5f, 50000, 262.5f, 0.5f, RED, GREEN);
    line(opaque, 470.5f, -50000, 482.5f, 50000, 0.5f, BLUE, WHITE);
    set_width(3);
    line(opaque, -1000, 500.25f, 70000, 520.75f, 0.5f, RED, GREEN);
}

static void draw_behind(void) {
    render_set_transform(render_perspective);
    static const float ws[6] = { -0.1f, -0.5f, -1, -4, 0.25f, 3 };
    for (int w = 0; w < 2; w++) {
        set_width(w ? 4 : 1);
        for (int i = 0; i < 6; i++) {
            const float x = 40 + i * 70 + w * 460, end_w = ws[i];
            // Down the frame, across it, and slanted, the second end with the w of the row
            line_w(x, 20, 1, x + 30, 250, end_w, RED, GREEN);
            line_w(20 + w * 480, 280 + i * 20, 1, 440 + w * 480, 290 + i * 20, end_w, BLUE, WHITE);
            line_w(x, 420, 2, x + 60, 530, end_w, GREEN, RED);
        }
    }
    render_set_transform(NULL);
}

// Lines through a viewport a fifth of the frame, in the middle of it: inside it, past it by less and by more than
// half of it, and across all of it
static void draw_viewport(void) {
    for (int w = 0; w < 2; w++) {
        set_width(w ? 4 : 1);
        sceGxmSetViewport(render_context, 240 + w * 480, RENDER_WIDTH / 10.0f, RENDER_HEIGHT / 2.0f,
                          -RENDER_HEIGHT / 10.0f, 0.0f, 1.0f);
        static const float ends[10][4] = {
            { 100, 100, 860, 150 },   { 480, 272, 1100, 300 },      { 480, 250, 1300, 200 }, { 480, 230, 3000, 100 },
            { 400, 272, 380, -100 },  { 440, 272, 420, -200 },      { 520, 272, 560, 900 },  { -700, 400, 1700, 440 },
            { 300, -900, 340, 1500 }, { -2000, -1500, 2500, 1800 },
        };
        for (int i = 0; i < 10; i++)
            line(opaque, ends[i][0], ends[i][1], ends[i][2], ends[i][3], 0.5f, RED, GREEN);
    }
    sceGxmSetViewport(render_context, RENDER_WIDTH / 2.0f, RENDER_WIDTH / 2.0f, RENDER_HEIGHT / 2.0f,
                      -RENDER_HEIGHT / 2.0f, 0.0f, 1.0f);
}

// The lines the stencil and depth captures write with: each width from 1 to 4 and 8, flat, upright and slanted both
// ways, between pixels
static void draw_written(float z) {
    static const unsigned int widths[5] = { 1, 2, 3, 4, 8 };
    for (int w = 0; w < 5; w++) {
        set_width(widths[w]);
        const float x = 20 + w * 185;
        line(no_color, x, 30.5f, x + 150, 30.5f, z, 0, 0);
        line(no_color, x + 0.25f, 60.25f, x + 150.25f, 70.75f, z, 0, 0);
        line(no_color, x + 20.5f, 100, x + 20.5f, 250, z, 0, 0);
        line(no_color, x + 50.75f, 100.5f, x + 62.25f, 250.5f, z, 0, 0);
        line(no_color, x + 80, 100, x + 150, 250, z, 0, 0);
        line(no_color, x + 150, 290, x, 400, z, 0, 0);
        // Ends off the frame
        line(no_color, x + 75, 440, x + 90, RENDER_HEIGHT + 300, z, 0, 0);
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    opaque = render_color_program(NULL);
    const SceGxmBlendInfo none = { SCE_GXM_COLOR_MASK_NONE,  SCE_GXM_BLEND_FUNC_NONE,   SCE_GXM_BLEND_FUNC_NONE,
                                   SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE,
                                   SCE_GXM_BLEND_FACTOR_ZERO };
    no_color = render_color_program(&none);

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    set_lines(1);
    draw_offscreen();
    set_lines(0);
    PRINT("draw lines that leave the frame", render_end());
    test_capture_display("offscreen");

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    set_lines(1);
    draw_behind();
    set_lines(0);
    PRINT("draw lines that go behind the eye", render_end());
    test_capture_display("behind");

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    set_lines(1);
    draw_viewport();
    set_lines(0);
    PRINT("draw lines through a small viewport", render_end());
    test_capture_display("viewport");

    // Lines replace the stencil with 0x5A, then a rectangle over the frame passes where it is 0x5A
    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                              SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    sceGxmSetBackStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                             SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    sceGxmSetFrontStencilRef(render_context, 0x5A);
    sceGxmSetBackStencilRef(render_context, 0x5A);
    set_lines(1);
    draw_written(0.5f);
    set_lines(0);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP,
                              SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0);
    sceGxmSetBackStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP,
                             SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0);
    render_rect(opaque, 0, 0, RENDER_WIDTH, RENDER_HEIGHT, 0.5f, GREEN);
    PRINT("draw lines into the stencil", render_end());
    test_capture_display("stencil");

    // Lines write a depth of 0.25 over the 1 of the frame, then a rectangle at 0.5 passes where the depth is less
    // than it
    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    set_lines(1);
    draw_written(0.25f);
    set_lines(0);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_GREATER);
    sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_GREATER);
    render_rect(opaque, 0, 0, RENDER_WIDTH, RENDER_HEIGHT, 0.5f, WHITE);
    PRINT("draw lines into the depth", render_end());
    test_capture_display("depth");

    test_exit();
    return 0;
}
