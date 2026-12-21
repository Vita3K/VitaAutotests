// How a color becomes a half on its way to an F16F16F16F16 color surface: rounding, values past the
// largest half (65504), infinities, NaN and values below the smallest half. Each value goes two ways,
// and both become halves on the GPU, where the fragment shader's half output packs them:
//  - as the clear shader's float4 uniform, which sceGxmSetUniformDataF stores as it is,
//  - as a float vertex color, which the color shader passes on.
// A Vita passes the vertex color to the fragment shader as 8 bit fractions, clamped to 0..1 with NaN
// as 1, so that way shows the precision of the color and not how the GPU packs large values.
// Each line holds the four halves of one pixel in memory order: red, green, blue, alpha.
#include <math.h>

#include "render.h"
#include "test.h"

#define PIXEL_BYTES 8

static const struct {
    float value;
    const char *name;
} values[] = {
    { 0.0f, "0" },
    { 0.5f, "0.5" },
    { 1.5f, "1.5" },
    { 100.0f, "100" },
    { 1000.1f, "1000.1" },
    { 65504.0f, "65504" },
    { 65519.0f, "65519" },
    { 65520.0f, "65520" },
    { 65521.0f, "65521" },
    { 65535.0f, "65535" },
    { 65536.0f, "65536" },
    { 65537.0f, "65537" },
    { 131072.0f, "131072" },
    { 70000.0f, "70000" },
    { 1e6f, "1e6" },
    { 1e30f, "1e30" },
    { INFINITY, "inf" },
    { NAN, "nan" },
    { 6.1e-5f, "6.1e-5" },
    { 6e-8f, "6e-8" },
    { 2e-8f, "2e-8" },
    { 1e-10f, "1e-10" },
};
#define VALUE_COUNT (int)(sizeof(values) / sizeof(values[0]))

static unsigned short *surface_data;

// Prints the four halves of the pixel at (x, y)
static void print_pixel(const char *how, const char *name, int x, int y) {
    const unsigned short *pixel = surface_data + (y * RENDER_WIDTH + x) * 4;
    char label[96];
    sceClibSnprintf(label, sizeof(label), "%s %s: red, green", how, name);
    PRINT(label, (pixel[0] << 16) | pixel[1]);
    sceClibSnprintf(label, sizeof(label), "%s %s: blue, alpha", how, name);
    PRINT(label, (pixel[2] << 16) | pixel[3]);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    surface_data = render_uncached_surface_memory(RENDER_WIDTH * RENDER_HEIGHT * PIXEL_BYTES);
    if (surface_data == NULL)
        test_exit();
    SceGxmColorSurface surface;
    PRINT("set up an F16F16F16F16 color surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, RENDER_WIDTH,
                                 RENDER_HEIGHT, RENDER_WIDTH, surface_data));
    SceGxmFragmentProgram *clear_half = render_clear_program_format(SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4);
    SceGxmFragmentProgram *color_half = render_color_program_format(SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4);
    PRINT("make the half fragment programs", clear_half != NULL && color_half != NULL);

    // The uniform way, one scene each, since a clear covers the whole surface. Green gets the
    // negated value, so both signs show.
    for (int i = 0; i < VALUE_COUNT; i++) {
        const float v = values[i].value;
        const float rgba[4] = { v, -v, 0.25f, 1.0f };
        render_begin_full_surface(&surface);
        render_clear_float(clear_half, rgba);
        const int ended = render_end_surface();
        if (ended < 0)
            PRINTF(ended, "clear with %s", values[i].name);
        print_pixel("uniform", values[i].name, 0, 0);
    }

    // The vertex color way, a 16x16 square for each value on a surface cleared to zero
    static const float zero[4] = { 0, 0, 0, 0 };
    render_begin_full_surface(&surface);
    render_clear_float(clear_half, zero);
    for (int i = 0; i < VALUE_COUNT; i++) {
        const float v = values[i].value;
        const float x0 = 16 + i * 32, x1 = x0 + 16;
        const render_float_color_vertex square[4] = {
            { x0, 16, 0.5f, v, -v, 0.25f, 1.0f },
            { x1, 16, 0.5f, v, -v, 0.25f, 1.0f },
            { x0, 32, 0.5f, v, -v, 0.25f, 1.0f },
            { x1, 32, 0.5f, v, -v, 0.25f, 1.0f },
        };
        render_float_colored(color_half, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, square, 4);
    }
    PRINT("draw the vertex colors", render_end_surface());
    for (int i = 0; i < VALUE_COUNT; i++)
        print_pixel("vertex color", values[i].name, 16 + i * 32 + 8, 24);

    test_exit();
    return 0;
}
