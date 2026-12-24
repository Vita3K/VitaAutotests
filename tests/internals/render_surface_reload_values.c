// The values the reload of a touched tile changes, for the formats whose reload isn't lossless. The
// surface is linear, 32 by 32 pixels (one 32 by 32 tile) with a stride of 32, at the base of a 16 KiB
// USER_RW_UNCACHE block. Before each case the first pixels, counted row by row, get the values under
// test, and every other pixel gets 0. Then one scene touches the tile without drawing over any of
// those values: one draw over the whole surface with every channel masked out, when the masked
// program can be made with the case's output register format, else a gray 0xFF808080 rectangle from
// (28, 28) to (32, 32), where no value under test is.
//
// It first prints the result of each setup step: setting up rendering, making the render target,
// making the surface memory, then making the color program and the masked program with HALF2 and
// HALF4 output registers. When one of the first three fails the test stops there. The cases:
// - SE5M9M9M9_BGR with 64 bit output and HALF4: 320 words, pixel 10 * e + t holds the exponent e from
//   0 to 31 in bits 27 to 31 and the mantissa triple t, R in bits 0 to 8, G in bits 9 to 17 and B in
//   bits 18 to 26. The triples t from 0 to 9 are (0, 0, 0), (1, 0, 0), (0, 1, 0), (0, 0, 1),
//   (1, 1, 1), (0x100, 0, 0), (0x1FF, 0x1FF, 0x1FF), (0xFF, 0x80, 1), (2, 4, 8) and (0x101, 0, 0x55).
// - U8U8_RG with gamma mode 0x1000, U8U8_GR with 0x1000 and U8U8_GR with 0x3000, all with 32 bit
//   output and HALF2: 512 pixels, pixel k from 0 to 255 holds k in its low byte and 255 - k in its
//   high byte, and pixel 256 + k holds k in both bytes
// - U8U8U8U8_ABGR with 64 bit output and HALF4, with no gamma mode and with 0x1000: 512 pixels, pixel
//   k from 0 to 255 holds k in each of its four bytes, and pixel 256 + k holds (k + 64 * b) & 0xFF in
//   its byte b
// For each case it prints the result of the init, and of the gamma mode set when the case has a
// mode. A case whose init or set fails, or that has no program to draw with, stops there, and a
// scene that can't begin gets no draw. Then it prints the result of the render, and when the render
// succeeded, each value that changed, in pixel order, with the old value in the label and the new
// one as the value, both as the pixel's bytes read as a little endian number, then how many of the
// values changed and how many stayed. Every value under test is read after the scene ended and
// before the case prints its render result.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 32
#define HEIGHT 32
#define BLOCK_SIZE (16 * 1024)
#define MAX_VALUES 512
#define GRAY 0xFF808080u
// The corner the gray rectangle covers, past every value under test
#define CORNER 28

#define F(name) SCE_GXM_BLEND_FACTOR_##name
#define FN(name) SCE_GXM_BLEND_FUNC_##name
#define C(name) SCE_GXM_COLOR_FORMAT_##name
#define S32 SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT
#define S64 SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT

// The R, G and B mantissas of the SE5M9M9M9 sweep
#define MANTISSA_COUNT 10
static const unsigned int mantissas[MANTISSA_COUNT][3] = {
    { 0, 0, 0 },     { 1, 0, 0 },           { 0, 1, 0 },           { 0, 0, 1 }, { 1, 1, 1 },
    { 0x100, 0, 0 }, { 0x1FF, 0x1FF, 0x1FF }, { 0x0FF, 0x080, 0x001 }, { 2, 4, 8 }, { 0x101, 0, 0x55 },
};

enum program_kind { P_HALF2, P_HALF4, PROGRAM_COUNT };

static const char *const program_names[PROGRAM_COUNT] = { "HALF2", "HALF4" };
static const SceGxmOutputRegisterFormat program_outputs[PROGRAM_COUNT] = {
    SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF2,
    SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4,
};

enum layout { L_SE5M9_SWEEP, L_TWO_BYTES, L_FOUR_BYTES };

struct reload_case {
    const char *name;
    SceGxmColorFormat format;
    SceGxmOutputRegisterSize size;
    enum program_kind program;
    // 0 leaves the gamma mode unset
    unsigned int mode;
    unsigned int bytes_per_pixel;
    enum layout layout;
};

static const struct reload_case cases[] = {
    { "SE5M9M9M9_BGR 64 bit HALF4", C(SE5M9M9M9_BGR), S64, P_HALF4, 0, 4, L_SE5M9_SWEEP },
    { "U8U8_RG 32 bit HALF2 gamma 1000", C(U8U8_RG), S32, P_HALF2, 0x1000, 2, L_TWO_BYTES },
    { "U8U8_GR 32 bit HALF2 gamma 1000", C(U8U8_GR), S32, P_HALF2, 0x1000, 2, L_TWO_BYTES },
    { "U8U8_GR 32 bit HALF2 gamma 3000", C(U8U8_GR), S32, P_HALF2, 0x3000, 2, L_TWO_BYTES },
    { "U8U8U8U8_ABGR 64 bit HALF4", C(U8U8U8U8_ABGR), S64, P_HALF4, 0, 4, L_FOUR_BYTES },
    { "U8U8U8U8_ABGR 64 bit HALF4 gamma 1000", C(U8U8U8U8_ABGR), S64, P_HALF4, 0x1000, 4, L_FOUR_BYTES },
};

static volatile unsigned char *mem;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_programs[PROGRAM_COUNT];
static SceGxmFragmentProgram *masked_programs[PROGRAM_COUNT];

static unsigned int value_count(const struct reload_case *rc) {
    return rc->layout == L_SE5M9_SWEEP ? 32 * MANTISSA_COUNT : MAX_VALUES;
}

// The value under test of pixel i, as read_pixel() reads it
static unsigned int value(const struct reload_case *rc, unsigned int i) {
    const unsigned int k = i & 0xFF;
    switch (rc->layout) {
    case L_SE5M9_SWEEP: {
        const unsigned int *m = mantissas[i % MANTISSA_COUNT];
        return ((i / MANTISSA_COUNT) << 27) | m[0] | (m[1] << 9) | (m[2] << 18);
    }
    case L_TWO_BYTES:
        return i < 256 ? k | ((255 - k) << 8) : k | (k << 8);
    case L_FOUR_BYTES:
        if (i < 256)
            return k * 0x01010101u;
        return k | (((k + 64) & 0xFF) << 8) | (((k + 128) & 0xFF) << 16) | (((k + 192) & 0xFF) << 24);
    }
    return 0;
}

// The bytes of pixel i, counted row by row, as a little endian number
static unsigned int read_pixel(const struct reload_case *rc, unsigned int i) {
    unsigned int result = 0;
    for (unsigned int b = 0; b < rc->bytes_per_pixel; b++)
        result |= (unsigned int)mem[i * rc->bytes_per_pixel + b] << (8 * b);
    return result;
}

static void fill(const struct reload_case *rc) {
    for (unsigned int i = 0; i < WIDTH * HEIGHT; i++) {
        const unsigned int v = i < value_count(rc) ? value(rc, i) : 0;
        for (unsigned int b = 0; b < rc->bytes_per_pixel; b++)
            mem[i * rc->bytes_per_pixel + b] = (v >> (8 * b)) & 0xFF;
    }
}

static void run_case(const struct reload_case *rc) {
    fill(rc);
    SceGxmColorSurface surface;
    const int init = sceGxmColorSurfaceInit(&surface, rc->format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, rc->size, WIDTH, HEIGHT, WIDTH,
                                            (void *)mem);
    PRINTF(init, "%s: init", rc->name);
    if (init < 0)
        return;
    if (rc->mode != 0) {
        const int set = sceGxmColorSurfaceSetGammaMode(&surface, rc->mode);
        PRINTF(set, "%s: set gamma mode", rc->name);
        if (set < 0)
            return;
    }
    SceGxmFragmentProgram *masked = masked_programs[rc->program];
    SceGxmFragmentProgram *color = color_programs[rc->program];
    if (masked == NULL && color == NULL)
        return;

    const int begin = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
    // The render result has the begin error when the scene didn't begin
    if (begin == 0) {
        if (masked != NULL)
            render_rect(masked, 0, 0, WIDTH, HEIGHT, 0.5f, GRAY);
        else
            render_rect(color, CORNER, CORNER, WIDTH, HEIGHT, 0.5f, GRAY);
    }
    const int render = render_end_surface();

    // The values are read before the render result is printed
    const unsigned int count = value_count(rc);
    static unsigned int now[MAX_VALUES];
    for (unsigned int i = 0; i < count; i++)
        now[i] = read_pixel(rc, i);

    PRINTF(render, "%s: render", rc->name);
    if (render < 0)
        return;
    unsigned int changed = 0;
    for (unsigned int i = 0; i < count; i++) {
        const unsigned int old = value(rc, i);
        if (now[i] == old)
            continue;
        changed++;
        if (rc->bytes_per_pixel == 2)
            PRINTF(now[i], "%s: value was %04X", rc->name, old);
        else
            PRINTF(now[i], "%s: value was %08X", rc->name, old);
    }
    PRINTF(changed, "%s: values changed, of %u", rc->name, count);
    PRINTF(count - changed, "%s: values that stayed, of %u", rc->name, count);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    const int target_result = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("make the render target", target_result);
    if (target_result < 0)
        test_exit();

    int error = 0;
    mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("make the surface memory", error);
    if (mem == NULL)
        test_exit();

    static const SceGxmBlendInfo masked = { SCE_GXM_COLOR_MASK_NONE, FN(NONE), FN(NONE), F(ONE), F(ZERO), F(ONE),
                                            F(ZERO) };
    for (int p = 0; p < PROGRAM_COUNT; p++) {
        error = 0;
        color_programs[p] = render_color_program_output(NULL, program_outputs[p], &error);
        PRINTF(error, "make the %s color program", program_names[p]);
        error = 0;
        masked_programs[p] = render_color_program_output(&masked, program_outputs[p], &error);
        PRINTF(error, "make the %s masked program", program_names[p]);
    }

    for (unsigned int c = 0; c < sizeof(cases) / sizeof(cases[0]); c++)
        run_case(&cases[c]);

    test_exit();
    return 0;
}
