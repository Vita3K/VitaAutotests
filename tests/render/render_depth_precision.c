// Depth: how precisely a Vita interpolates depth and compares it with the 24 bits it stores. A pixel
// is white where the second of two draws passes the depth test. Captures:
// - slopes: planes rising 16 or 64 steps of 2^-24 across or down, then flat rectangles at each step
//   with the test less, which shows where the stored plane passes each step
// - equal: a plane drawn again over itself with the test equal, the same way, split along the other
//   diagonal, as separate triangles and with its vertices in another order
// - bias: flat and slanted rectangles over slanted and flat planes, with depth biases of each size
#include "capture.h"
#include "render.h"
#include "test.h"

#define STEP (1.0f / 16777216)
#define WHITE 0xFFFFFFFF
#define GRAY 0xFF404040

static SceGxmFragmentProgram *opaque;

static void set_depth(SceGxmDepthFunc func, int write) {
    const SceGxmDepthWriteMode mode = write ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED;
    sceGxmSetFrontDepthFunc(render_context, func);
    sceGxmSetBackDepthFunc(render_context, func);
    sceGxmSetFrontDepthWriteEnable(render_context, mode);
    sceGxmSetBackDepthWriteEnable(render_context, mode);
}

static void set_bias(int factor, int units) {
    sceGxmSetFrontDepthBias(render_context, factor, units);
    sceGxmSetBackDepthBias(render_context, factor, units);
}

// A quad from (x0, y0) to (x1, y1), with depth z00 at the top left, z10 top right, z01 bottom left and
// z11 bottom right, split from the top right to the bottom left, or the other way
static void plane(float x0, float y0, float x1, float y1, float z00, float z10, float z01, float z11, int other_split,
                  unsigned int color) {
    const render_color_vertex tl = { x0, y0, z00, color }, tr = { x1, y0, z10, color }, bl = { x0, y1, z01, color },
                              br = { x1, y1, z11, color };
    const render_color_vertex strips[2][4] = { { tl, tr, bl, br }, { tr, br, tl, bl } };
    render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, strips[other_split ? 1 : 0], 4);
}

static void draw_slopes(void) {
    // For each base depth and rise: a plane rising across the row, then a flat rectangle at a step
    // of the rise, a row for each step
    static const struct {
        float base;
        int rise, every;
    } sets[] = { { 0.5f, 16, 1 }, { 0.25f, 16, 1 }, { 0.9375f, 16, 1 }, { 0.5f, 64, 4 } };
    for (int s = 0; s < 4; s++) {
        for (int i = 0; i < 16; i++) {
            const float y = 4 + (s * 16 + i) * 6, base = sets[s].base;
            set_depth(SCE_GXM_DEPTH_FUNC_ALWAYS, 1);
            plane(16, y, 944, y + 5, base, base + sets[s].rise * STEP, base, base + sets[s].rise * STEP, 0, GRAY);
            set_depth(SCE_GXM_DEPTH_FUNC_LESS, 0);
            const float z = base + i * sets[s].every * STEP;
            plane(16, y, 944, y + 5, z, z, z, z, 0, WHITE);
        }
    }
    // Planes rising 16 steps down a column, and a flat rectangle at a step of it in each column
    for (int i = 0; i < 16; i++) {
        const float x = 16 + i * 58;
        set_depth(SCE_GXM_DEPTH_FUNC_ALWAYS, 1);
        plane(x, 395, x + 54, 540, 0.5f, 0.5f, 0.5f + 16 * STEP, 0.5f + 16 * STEP, 0, GRAY);
        set_depth(SCE_GXM_DEPTH_FUNC_LESS, 0);
        const float z = 0.5f + i * STEP;
        plane(x, 395, x + 54, 540, z, z, z, z, 0, WHITE);
    }
}

static void draw_equal(void) {
    // A plane whose depth changes across and down, drawn with writes, then again with the test equal.
    // The corners are on one plane, so either split draws the same one.
    static const float z[4] = { 0.3f, 0.3531f, 0.4172f, 0.4703f };
    for (int i = 0; i < 4; i++) {
        const float x = 8 + (i % 2) * 476, y = 8 + (i / 2) * 270, x1 = x + 468, y1 = y + 262;
        set_depth(SCE_GXM_DEPTH_FUNC_ALWAYS, 1);
        plane(x, y, x1, y1, z[0], z[1], z[2], z[3], 0, GRAY);
        set_depth(SCE_GXM_DEPTH_FUNC_EQUAL, 0);
        if (i < 2) {
            // The same way, then split along the other diagonal
            plane(x, y, x1, y1, z[0], z[1], z[2], z[3], i, WHITE);
        } else {
            // As two triangles, their vertices in the strip's order, then each starting from another
            const render_color_vertex tl = { x, y, z[0], WHITE }, tr = { x1, y, z[1], WHITE },
                                      bl = { x, y1, z[2], WHITE }, br = { x1, y1, z[3], WHITE };
            const render_color_vertex lists[2][6] = { { tl, tr, bl, tr, br, bl }, { tr, bl, tl, br, bl, tr } };
            render_colored(opaque, SCE_GXM_PRIMITIVE_TRIANGLES, lists[i - 2], 6);
        }
    }
}

static void draw_bias(void) {
    // Over a plane rising 128 steps across, a flat rectangle at its middle with a bias in units: the
    // test passes from where the plane is above the rectangle's depth plus the bias
    static const int units[10] = { 0, -1, -2, -4, -16, 1, 4, 16, -256, 256 };
    for (int i = 0; i < 10; i++) {
        const float y = 4 + i * 20;
        set_depth(SCE_GXM_DEPTH_FUNC_ALWAYS, 1);
        plane(16, y, 944, y + 16, 0.5f - 64 * STEP, 0.5f + 64 * STEP, 0.5f - 64 * STEP, 0.5f + 64 * STEP, 0, GRAY);
        set_depth(SCE_GXM_DEPTH_FUNC_LESS, 0);
        set_bias(0, units[i]);
        plane(16, y, 944, y + 16, 0.5f, 0.5f, 0.5f, 0.5f, 0, WHITE);
        set_bias(0, 0);
    }
    // Over a flat plane, a rectangle rising across it, slowly and quickly, with a bias in factors of
    // the slope
    static const int factors[6] = { 0, -1, -4, -16, 1, 16 };
    for (int i = 0; i < 12; i++) {
        const float y = 210 + i * 27, rise = (i % 2 ? 4096 : 128) * STEP;
        set_depth(SCE_GXM_DEPTH_FUNC_ALWAYS, 1);
        plane(16, y, 944, y + 23, 0.5f, 0.5f, 0.5f, 0.5f, 0, GRAY);
        set_depth(SCE_GXM_DEPTH_FUNC_LESS, 0);
        set_bias(factors[i / 2], 0);
        plane(16, y, 944, y + 23, 0.5f - rise / 2, 0.5f + rise / 2, 0.5f - rise / 2, 0.5f + rise / 2, 0, WHITE);
        set_bias(0, 0);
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
    draw_slopes();
    PRINT("draw the slopes", render_end());
    test_capture_display("slopes");

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    draw_equal();
    PRINT("draw planes again", render_end());
    test_capture_display("equal");

    PRINT("begin a frame", render_begin());
    render_clear(0xFF000000);
    draw_bias();
    PRINT("draw with depth biases", render_end());
    test_capture_display("bias");

    test_exit();
    return 0;
}
