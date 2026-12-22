// Blending within one draw: triangles of a single draw that cover the same pixels blend one after the
// other, in the order the draw lists them, each over what the ones before it left. A renderer that
// reads the frame once for a whole draw, or that reorders its triangles, gets other colors. Each cell
// is one draw of 8 or more triangles. Captures:
// - over: alpha blending, and a draw that multiplies the frame
// - depth: the same draws with the depth test and write on, the triangles of a draw going nearer,
//   farther or alternating between two depths
// - folded: strips and fans that fold over themselves
#include "capture.h"
#include "render.h"
#include "test.h"

#define COLUMNS 4
#define CELL_W (RENDER_WIDTH / COLUMNS)
#define CELL_H (RENDER_HEIGHT / 2)
#define QUADS 12

static SceGxmFragmentProgram *opaque, *over, *multiply;

static const unsigned int colors[6] = { 0x800000FF, 0x8000FF00, 0x80FF0000, 0xC000FFFF, 0x40FF00FF, 0x80FFFFFF };

static int add_quad(render_color_vertex *out, float x0, float y0, float x1, float y1, float z, unsigned int color) {
    const render_color_vertex tl = { x0, y0, z, color }, tr = { x1, y0, z, color }, bl = { x0, y1, z, color },
                              br = { x1, y1, z, color };
    const render_color_vertex six[6] = { tl, tr, bl, tr, br, bl };
    for (int i = 0; i < 6; i++)
        out[i] = six[i];
    return 6;
}

// The depth of quad i of a cell: none, going nearer, going farther, or alternating
static float depth_of(int mode, int i) {
    switch (mode) {
    case 1:
        return 0.9f - i * 0.05f;
    case 2:
        return 0.2f + i * 0.05f;
    case 3:
        return i % 2 ? 0.3f : 0.6f;
    default:
        return 0.5f;
    }
}

// One draw for each cell of a row. With depths, the depth of each quad goes a way that the cell picks.
static void draw_row(int row, int depths) {
    render_color_vertex vertices[QUADS * 2 * 6];
    for (int cell = 0; cell < COLUMNS; cell++) {
        const float x = cell * CELL_W + 8, y = row * CELL_H + 8, w = CELL_W - 16, h = CELL_H - 16;
        const int depth_mode = depths ? 1 + (row * COLUMNS + cell) % 3 : 0;
        int count = 0;
        SceGxmFragmentProgram *program = over;
        switch (row * COLUMNS + cell) {
        case 0:
            // Each quad over half of the one before it
            for (int i = 0; i < QUADS; i++)
                count += add_quad(vertices + count, x + i * 12, y + i * 12, x + i * 12 + 80, y + i * 12 + 100,
                                  depth_of(depth_mode, i), colors[i % 6]);
            break;
        case 1:
            // The same quads listed from the last to the first
            for (int i = QUADS - 1; i >= 0; i--)
                count += add_quad(vertices + count, x + i * 12, y + i * 12, x + i * 12 + 80, y + i * 12 + 100,
                                  depth_of(depth_mode, i), colors[i % 6]);
            break;
        case 2:
            // Quads that don't touch, then one over all of them
            for (int i = 0; i < QUADS; i++)
                count += add_quad(vertices + count, x + (i % 4) * 55, y + (i / 4) * 80, x + (i % 4) * 55 + 45,
                                  y + (i / 4) * 80 + 70, depth_of(depth_mode, i), colors[i % 6]);
            count += add_quad(vertices + count, x + 20, y + 30, x + w - 30, y + h - 40, depth_of(depth_mode, QUADS),
                              0x80FFFFFF);
            break;
        case 3:
            // Quads that don't touch at all
            for (int i = 0; i < QUADS * 2; i++)
                count += add_quad(vertices + count, x + (i % 6) * 37, y + (i / 6) * 60, x + (i % 6) * 37 + 30,
                                  y + (i / 6) * 60 + 50, depth_of(depth_mode, i), colors[i % 6]);
            break;
        case 4:
            // Every quad over the same pixels
            for (int i = 0; i < QUADS; i++)
                count += add_quad(vertices + count, x + 20, y + 20, x + 160, y + 200, depth_of(depth_mode, i),
                                  colors[i % 6]);
            break;
        case 5:
            // Quads that share an edge and no pixel, then the same row again half a quad over
            for (int pass = 0; pass < 2; pass++) {
                for (int i = 0; i < 6; i++)
                    count += add_quad(vertices + count, x + i * 32 + pass * 16, y + 20 + pass * 60,
                                      x + i * 32 + 32 + pass * 16, y + 140 + pass * 60,
                                      depth_of(depth_mode, pass * 6 + i), colors[i]);
            }
            break;
        case 6:
            // Multiplying: each quad darkens what is under it, twice where two of them meet
            program = multiply;
            for (int i = 0; i < QUADS; i++)
                count += add_quad(vertices + count, x + i * 14, y + 10 + (i % 3) * 50, x + i * 14 + 70,
                                  y + 110 + (i % 3) * 50, depth_of(depth_mode, i), 0xFFC0C0C0 - i * 0x00100500);
            break;
        default:
            // Thin slanted triangles from one corner, each over a part of the one before
            for (int i = 0; i < QUADS * 2; i++) {
                const float z = depth_of(depth_mode, i);
                vertices[count++] = (render_color_vertex){ x, y, z, colors[i % 6] };
                vertices[count++] = (render_color_vertex){ x + w - i * 8, y + i * 10, z, colors[i % 6] };
                vertices[count++] = (render_color_vertex){ x + w - i * 8 - 40, y + i * 10 + 30, z, colors[i % 6] };
            }
            break;
        }
        // The frame under the draw, gray for the blends to show against, and white for the multiply
        render_rect(opaque, x - 4, y - 4, x + w + 4, y + h + 4, 1.0f, program == multiply ? 0xFFFFFFFF : 0xFF404040);
        render_colored(program, SCE_GXM_PRIMITIVE_TRIANGLES, vertices, count);
    }
}

// Strips that go right and back over themselves, and fans that go around their first vertex more than once
static void draw_folded(void) {
    for (int cell = 0; cell < COLUMNS * 2; cell++) {
        const float x = (cell % COLUMNS) * CELL_W + 8, y = (cell / COLUMNS) * CELL_H + 8, w = CELL_W - 16,
                    h = CELL_H - 16;
        render_color_vertex vertices[40];
        int count = 0;
        render_rect(opaque, x - 4, y - 4, x + w + 4, y + h + 4, 1.0f, 0xFF404040);
        if (cell < COLUMNS) {
            // A strip going right and back, lower each time, cell picks how far each row drops
            const float drop = 8 + cell * 14;
            for (int i = 0; i < 20; i++) {
                const int column = i % 10 < 5 ? i % 10 : 9 - i % 10;
                const float px = x + column * 45 + (i % 2) * 10, py = y + 10 + (i / 5) * drop + (i % 2) * 60;
                vertices[count++] = (render_color_vertex){ px, py, 0.5f, colors[i % 6] };
            }
            render_colored(over, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, vertices, count);
        } else {
            // A fan whose triangles go around its first vertex more than once
            const int turns = cell - COLUMNS + 1;
            vertices[count++] = (render_color_vertex){ x + w / 2, y + h / 2, 0.5f, 0x80FFFFFF };
            static const float ring[8][2] = { { 1, 0 },  { 0.7f, 0.7f },   { 0, 1 },  { -0.7f, 0.7f },
                                              { -1, 0 }, { -0.7f, -0.7f }, { 0, -1 }, { 0.7f, -0.7f } };
            for (int i = 0; i <= 8 * turns && count < 40; i++) {
                const float reach = 60 + (i % 3) * 20;
                vertices[count++] = (render_color_vertex){ x + w / 2 + ring[i % 8][0] * reach,
                                                           y + h / 2 + ring[i % 8][1] * reach, 0.5f, colors[i % 6] };
            }
            render_colored(over, SCE_GXM_PRIMITIVE_TRIANGLE_FAN, vertices, count);
        }
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    opaque = render_color_program(NULL);
    const SceGxmBlendInfo alpha = { SCE_GXM_COLOR_MASK_ALL,         SCE_GXM_BLEND_FUNC_ADD,
                                    SCE_GXM_BLEND_FUNC_ADD,         SCE_GXM_BLEND_FACTOR_SRC_ALPHA,
                                    SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
                                    SCE_GXM_BLEND_FACTOR_ONE,       SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA };
    over = render_color_program(&alpha);
    const SceGxmBlendInfo times = { SCE_GXM_COLOR_MASK_ALL,         SCE_GXM_BLEND_FUNC_ADD,    SCE_GXM_BLEND_FUNC_ADD,
                                    SCE_GXM_BLEND_FACTOR_DST_COLOR, SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE,
                                    SCE_GXM_BLEND_FACTOR_ZERO };
    multiply = render_color_program(&times);

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    draw_row(0, 0);
    draw_row(1, 0);
    PRINT("blend the triangles of each draw", render_end());
    test_capture_display("over");

    // With the depth test: a triangle only blends where it is as near as, or nearer than, what the draw has written
    // so far. The gray under a cell is at depth 1, which the frame starts with.
    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
    sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    draw_row(0, 1);
    draw_row(1, 1);
    PRINT("blend with the depth test", render_end());
    test_capture_display("depth");

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    draw_folded();
    PRINT("blend strips and fans that fold over themselves", render_end());
    test_capture_display("folded");

    test_exit();
    return 0;
}
