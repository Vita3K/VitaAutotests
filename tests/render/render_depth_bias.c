// Checks the depth bias of flat rectangles in units, and of slopes along x or y in factors.
// One unit is the step between two 32 bit floats near the depth, whatever the format of the depth surface is. For
// each format, base depth and number of units, two green rectangles are drawn with that bias. Half as many steps away
// from the base as the bias moves them, they end up on the other side of it. Twice as many steps away, they stay on
// their side. The base depths are 0.75, 0.375, 0.01 and 1.5 * 2^-20.
// One factor moves a triangle by its change of depth over one pixel, so the edge where it goes through the blue
// rectangle moves by as many pixels as the factor.
#include <math.h>
#include <stdio.h>

#include "depth_bias.h"

#define UNITS_COUNT 4
#define DEPTH_COUNT 4
#define ROW_HEIGHT 4

static const int units[UNITS_COUNT] = { -16, -8, 8, 15 };
static const float depths[DEPTH_COUNT] = { 0.75f, 0.375f, 0.01f, 1.5f / (1 << 20) };

static void run_units(const char *name, SceGxmDepthStencilFormat format) {
    int error = bias_begin(format);
    if (error == 0) {
        for (int i = 0; i < DEPTH_COUNT * UNITS_COUNT; i++) {
            const float base = depths[i / UNITS_COUNT], y = (float)(i * ROW_HEIGHT);
            const int bias = units[i % UNITS_COUNT];
            int exponent;
            frexpf(base, &exponent);
            const float step = ldexpf(1.0f, exponent - 24);
            bias_set_depth(SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_WRITE_ENABLED);
            render_rect(program, 0, y, SIZE, y + ROW_HEIGHT, base, BLUE);
            bias_set_depth(SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_DEPTH_WRITE_DISABLED);
            sceGxmSetFrontDepthBias(render_context, 0, bias);
            render_rect(program, 0, y, SIZE / 2, y + ROW_HEIGHT, base - (float)(bias / 2) * step, GREEN);
            render_rect(program, SIZE / 2, y, SIZE, y + ROW_HEIGHT, base - (float)(bias * 2) * step, GREEN);
            sceGxmSetFrontDepthBias(render_context, 0, 0);
        }
        error = render_end_surface();
    }
    PRINTF(error, "%s: scene", name);
    for (int i = 0; i < DEPTH_COUNT * UNITS_COUNT; i++) {
        unsigned int near = 0, far = 0;
        for (unsigned int y = i * ROW_HEIGHT; y < (i + 1u) * ROW_HEIGHT; y++) {
            for (unsigned int x = 0; x < SIZE / 2; x++) {
                near += pixels[y * SIZE + x] == GREEN;
                far += pixels[y * SIZE + SIZE / 2 + x] == GREEN;
            }
        }
        PRINTF(near, "%s, depth %d, %d units: pixels that pass from half as far", name, i / UNITS_COUNT,
               units[i % UNITS_COUNT]);
        PRINTF(far, "%s, depth %d, %d units: pixels that pass from twice as far", name, i / UNITS_COUNT,
               units[i % UNITS_COUNT]);
    }
}

int main(void) {
    bias_setup();
    run_units("D16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16);
    run_units("S8D24", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24);
    run_units("DF32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32);
    static const int factors[] = { -16, -8, -4, 0, 4, 8, 12 };
    for (unsigned int i = 0; i < sizeof(factors) / sizeof(factors[0]); i++) {
        char name[48];
        snprintf(name, sizeof(name), "factor %d, deeper to the right", factors[i]);
        bias_run_slope(name, 1, 0, factors[i], 0, SCE_GXM_TWO_SIDED_DISABLED, 0);
        snprintf(name, sizeof(name), "factor %d, deeper to the left", factors[i]);
        bias_run_slope(name, -1, 0, factors[i], 0, SCE_GXM_TWO_SIDED_DISABLED, 0);
        snprintf(name, sizeof(name), "factor %d, deeper down", factors[i]);
        bias_run_slope(name, 0, 1, factors[i], 0, SCE_GXM_TWO_SIDED_DISABLED, 0);
    }
    test_exit();
    return 0;
}
