// The precision of a vertex color on its way to the fragment shader. color_v writes its float color to
// COLOR0, and fragment shaders that declare COLOR0 as float4, half4, fixed (10 bit) or uchar take it.
// Each of those shaders writes nothing to its output register, so the pixel shows the first two
// registers of the input as the hardware iterated it, bit for bit, on an F16F16F16F16 surface.
//
// Each value draws a square of one color (value, -value, 0.25, 1), and a strip from 0 at its left to
// 1 at its right shows the precision of interpolation. Each line holds one register: for float the
// bits of red, then of green, for half red and green, then blue and alpha, for uchar the four bytes
// as 0xAABBGGRR. A uchar input takes one register, so its second one isn't printed.
#include "render.h"
#include "test.h"

#define PIXEL_BYTES 8

static const struct {
    float value;
    const char *name;
} values[] = {
    { 0.5f, "0.5" }, { 0.3f, "0.3" }, { 0.1f, "0.1" }, { 0.001f, "0.001" },
    { 1.5f, "1.5" }, { 100.0f, "100" }, { 0.0f, "0" },
};
#define VALUE_COUNT (int)(sizeof(values) / sizeof(values[0]))

static const struct {
    const SceGxmProgram *const *gxp;
    const char *name;
    int registers; // printed
} inputs[] = {
    { &color_float_raw_f_gxp, "float", 2 },
    { &color_half_raw_f_gxp, "half", 2 },
    { &color_fixed_raw_f_gxp, "fixed", 2 },
    { &color_uchar_raw_f_gxp, "uchar", 1 },
};
#define INPUT_COUNT (int)(sizeof(inputs) / sizeof(inputs[0]))

// The strip's pixels whose registers are printed, from its left
static const int strip_pixels[] = { 0, 1, 100, 255 };
#define STRIP_WIDTH 256

static unsigned short *surface_data;

static void print_registers(const char *input, const char *what, int registers, int x, int y) {
    const unsigned short *pixel = surface_data + (y * RENDER_WIDTH + x) * 4;
    for (int r = 0; r < registers; r++)
        PRINTF(((unsigned int)pixel[r * 2 + 1] << 16) | pixel[r * 2], "%s %s: register %d", input, what, r);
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
    PRINT("make the clear program", clear_half != NULL);

    for (int input = 0; input < INPUT_COUNT; input++) {
        SceGxmFragmentProgram *program =
            render_color_program_from(*inputs[input].gxp, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4);
        if (program == NULL) {
            PRINTF(-1, "make the %s program", inputs[input].name);
            continue;
        }

        static const float zero[4] = { 0, 0, 0, 0 };
        render_begin_full_surface(&surface);
        render_clear_float(clear_half, zero);
        // A 16x16 square for each value in the first row
        for (int i = 0; i < VALUE_COUNT; i++) {
            const float v = values[i].value;
            const float x0 = 16 + i * 32, x1 = x0 + 16;
            const render_float_color_vertex square[4] = {
                { x0, 16, 0.5f, v, -v, 0.25f, 1.0f },
                { x1, 16, 0.5f, v, -v, 0.25f, 1.0f },
                { x0, 32, 0.5f, v, -v, 0.25f, 1.0f },
                { x1, 32, 0.5f, v, -v, 0.25f, 1.0f },
            };
            render_float_colored(program, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, square, 4);
        }
        // The strip from 0 to 1 in red, and 1 to 0 in green, in the second row
        const render_float_color_vertex strip[4] = {
            { 16, 48, 0.5f, 0.0f, 1.0f, 0.25f, 1.0f },
            { 16 + STRIP_WIDTH, 48, 0.5f, 1.0f, 0.0f, 0.25f, 1.0f },
            { 16, 64, 0.5f, 0.0f, 1.0f, 0.25f, 1.0f },
            { 16 + STRIP_WIDTH, 64, 0.5f, 1.0f, 0.0f, 0.25f, 1.0f },
        };
        render_float_colored(program, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, strip, 4);
        const int drawn = render_end_surface();
        if (drawn < 0)
            PRINTF(drawn, "draw with the %s program", inputs[input].name);

        char what[32];
        for (int i = 0; i < VALUE_COUNT; i++) {
            sceClibSnprintf(what, sizeof(what), "color %s", values[i].name);
            print_registers(inputs[input].name, what, inputs[input].registers, 16 + i * 32 + 8, 24);
        }
        for (int i = 0; i < (int)(sizeof(strip_pixels) / sizeof(strip_pixels[0])); i++) {
            sceClibSnprintf(what, sizeof(what), "strip pixel %d", strip_pixels[i]);
            print_registers(inputs[input].name, what, inputs[input].registers, 16 + strip_pixels[i], 56);
        }
    }

    test_exit();
    return 0;
}
