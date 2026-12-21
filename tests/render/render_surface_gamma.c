// Checks sceGxmColorSurfaceSetGammaMode on color surfaces: which formats and output register sizes
// take which gamma mode, what a draw stores with each mode, and what the reload of the pixels no
// draw covers stores. Every surface is linear, 32 by 8 pixels with a stride of 32, at the base of a
// 64 KiB USER_RW_UNCACHE block, so the whole surface is in one 32 by 32 tile.
//
// It prints the values of SCE_GXM_COLOR_SURFACE_GAMMA_NONE, _R, _GR and _BGR first, then the results
// of the setup and of making the color program with UCHAR4, HALF2 and HALF4 output registers.
//
// Modes: for each format below with 32 bit output registers, and with 64 bit ones too for
// U8U8U8U8_ABGR, U8U8U8U8_BGRA, U8U8U8_BGR, U5U6U5_BGR, U4U4U4U4_ABGR and U1U5U5U5_ABGR, it prints
// the result of sceGxmColorSurfaceInit, then sets the modes 0x1000, 0x2000, 0x3000 and 0 in that
// order on the same surface, and prints the result of each set and the mode that
// sceGxmColorSurfaceGetGammaMode reads back after it. The formats are U8U8U8U8 in the orders ABGR,
// ARGB, RGBA and BGRA, U8U8U8 in BGR and RGB, U8U8 in GR, RG, RA and AR, U8_R, U8_A, U5U6U5_BGR,
// U4U4U4U4_ABGR and U1U5U5U5_ABGR. A format whose init fails skips its modes.
//
// Draws: each case is a format, an output register size, a program output and a mode, from the list
// in draws[]. Before it, columns 0 to 23 hold 0x5A in every byte, and the pixel k from 0 to 63 of
// columns 24 to 31, counted row by row, holds 4 * k + b in its byte b. The case draws six flat
// rectangles, each 4 pixels wide over all 8 rows, at x = 4 * c for color c of 0xFF404040, 0xFF808080,
// 0xFFC0C0C0, 0xFFFFFFFF, 0xFF0080FF and 0x80C08040 (colors are 0xAABBGGRR), and nothing over
// columns 24 to 31, which are in the same tile as the draws. For each case it prints the result of
// the init and the set, and a case whose init or set fails, or whose program wasn't made, stops
// there, and a scene that can't begin gets no draws. Then it prints the result of the render, the
// stored pixel (4 * c + 1, 4) of each color as its bytes read as a little endian number, how many
// drawn pixels differ from the printed pixel of their rectangle, how many of the 64 pixels of
// columns 24 to 31 changed, and the first three of them that changed, with the old value in the
// label and the new one as the value.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 32
#define HEIGHT 8
#define BLOCK_SIZE (64 * 1024)
#define FILL_BYTE 0x5A
#define COLOR_COUNT 6
#define RECT_W 4
// The first column no draw covers
#define RELOAD_X (COLOR_COUNT * RECT_W)
#define RELOAD_W (WIDTH - RELOAD_X)
#define RELOAD_COUNT (RELOAD_W * HEIGHT)
#define MAX_REPORTED 3

#define C(name) SCE_GXM_COLOR_FORMAT_##name
#define S32 SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT
#define S64 SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT

static const unsigned int colors[COLOR_COUNT] = {
    0xFF404040, 0xFF808080, 0xFFC0C0C0, 0xFFFFFFFF, 0xFF0080FF, 0x80C08040,
};

struct format_info {
    const char *name;
    SceGxmColorFormat format;
    unsigned int bytes_per_pixel;
    // Also tried with 64 bit output registers in the modes part
    int wide;
};

enum {
    F_U8U8U8U8_ABGR,
    F_U8U8U8U8_ARGB,
    F_U8U8U8U8_RGBA,
    F_U8U8U8U8_BGRA,
    F_U8U8U8_BGR,
    F_U8U8U8_RGB,
    F_U8U8_GR,
    F_U8U8_RG,
    F_U8U8_RA,
    F_U8U8_AR,
    F_U8_R,
    F_U8_A,
    F_U5U6U5_BGR,
    F_U4U4U4U4_ABGR,
    F_U1U5U5U5_ABGR,
    FORMAT_COUNT
};

static const struct format_info formats[FORMAT_COUNT] = {
    [F_U8U8U8U8_ABGR] = { "U8U8U8U8_ABGR", C(U8U8U8U8_ABGR), 4, 1 },
    [F_U8U8U8U8_ARGB] = { "U8U8U8U8_ARGB", C(U8U8U8U8_ARGB), 4, 0 },
    [F_U8U8U8U8_RGBA] = { "U8U8U8U8_RGBA", C(U8U8U8U8_RGBA), 4, 0 },
    [F_U8U8U8U8_BGRA] = { "U8U8U8U8_BGRA", C(U8U8U8U8_BGRA), 4, 1 },
    [F_U8U8U8_BGR] = { "U8U8U8_BGR", C(U8U8U8_BGR), 3, 1 },
    [F_U8U8U8_RGB] = { "U8U8U8_RGB", C(U8U8U8_RGB), 3, 0 },
    [F_U8U8_GR] = { "U8U8_GR", C(U8U8_GR), 2, 0 },
    [F_U8U8_RG] = { "U8U8_RG", C(U8U8_RG), 2, 0 },
    [F_U8U8_RA] = { "U8U8_RA", C(U8U8_RA), 2, 0 },
    [F_U8U8_AR] = { "U8U8_AR", C(U8U8_AR), 2, 0 },
    [F_U8_R] = { "U8_R", C(U8_R), 1, 0 },
    [F_U8_A] = { "U8_A", C(U8_A), 1, 0 },
    [F_U5U6U5_BGR] = { "U5U6U5_BGR", C(U5U6U5_BGR), 2, 1 },
    [F_U4U4U4U4_ABGR] = { "U4U4U4U4_ABGR", C(U4U4U4U4_ABGR), 2, 1 },
    [F_U1U5U5U5_ABGR] = { "U1U5U5U5_ABGR", C(U1U5U5U5_ABGR), 2, 1 },
};

static const unsigned int modes[] = { 0x1000, 0x2000, 0x3000, 0 };

enum program_kind { P_UCHAR4, P_HALF2, P_HALF4, PROGRAM_COUNT };

static const char *const program_names[PROGRAM_COUNT] = { "UCHAR4", "HALF2", "HALF4" };
static const SceGxmOutputRegisterFormat program_outputs[PROGRAM_COUNT] = {
    SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
    SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF2,
    SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4,
};

struct draw_case {
    int format;
    SceGxmOutputRegisterSize size;
    enum program_kind program;
    unsigned int mode;
};

static const struct draw_case draws[] = {
    { F_U8U8_GR, S32, P_UCHAR4, 0 },
    { F_U8U8_GR, S32, P_UCHAR4, 0x1000 },
    { F_U8U8_GR, S32, P_UCHAR4, 0x3000 },
    { F_U8U8_GR, S32, P_HALF2, 0 },
    { F_U8U8_GR, S32, P_HALF2, 0x1000 },
    { F_U8U8_GR, S32, P_HALF2, 0x3000 },
    { F_U8U8_RG, S32, P_HALF2, 0x1000 },
    { F_U8U8_RG, S32, P_HALF2, 0x3000 },
    { F_U8U8_RA, S32, P_HALF2, 0x1000 },
    { F_U8U8_AR, S32, P_HALF2, 0x1000 },
    { F_U8_R, S32, P_UCHAR4, 0x1000 },
    { F_U8_R, S32, P_HALF2, 0x1000 },
    { F_U8_A, S32, P_HALF2, 0x1000 },
    { F_U8U8U8U8_ABGR, S64, P_HALF4, 0 },
    { F_U8U8U8U8_ABGR, S64, P_HALF4, 0x1000 },
    { F_U8U8U8U8_ABGR, S64, P_HALF4, 0x3000 },
    { F_U8U8U8U8_BGRA, S64, P_HALF4, 0x1000 },
    { F_U8U8U8_BGR, S64, P_HALF4, 0x1000 },
    { F_U5U6U5_BGR, S64, P_HALF4, 0x1000 },
    { F_U4U4U4U4_ABGR, S64, P_HALF4, 0x1000 },
    { F_U1U5U5U5_ABGR, S64, P_HALF4, 0x1000 },
};

static volatile unsigned char *mem;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *programs[PROGRAM_COUNT];

static const char *size_name(SceGxmOutputRegisterSize size) {
    return size == S64 ? "64 bit" : "32 bit";
}

// The byte fill() gives byte b of pixel k of columns 24 to 31
static unsigned int reload_byte(unsigned int k, unsigned int b) {
    return (4 * k + b) & 0xFF;
}

// The bytes of pixel (x, y) as a little endian number
static unsigned int read_pixel(const struct format_info *fi, int x, int y) {
    const unsigned int offset = (y * WIDTH + x) * fi->bytes_per_pixel;
    unsigned int value = 0;
    for (unsigned int b = 0; b < fi->bytes_per_pixel; b++)
        value |= (unsigned int)mem[offset + b] << (8 * b);
    return value;
}

// What fill() gives pixel k of columns 24 to 31, as read_pixel() reads it
static unsigned int filled_reload_pixel(const struct format_info *fi, unsigned int k) {
    unsigned int value = 0;
    for (unsigned int b = 0; b < fi->bytes_per_pixel; b++)
        value |= reload_byte(k, b) << (8 * b);
    return value;
}

static void fill(const struct format_info *fi) {
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            const unsigned int offset = (y * WIDTH + x) * fi->bytes_per_pixel;
            const unsigned int k = y * RELOAD_W + (x - RELOAD_X);
            for (unsigned int b = 0; b < fi->bytes_per_pixel; b++)
                mem[offset + b] = x < RELOAD_X ? FILL_BYTE : reload_byte(k, b);
        }
    }
}

static int init_surface(SceGxmColorSurface *surface, const struct format_info *fi, SceGxmOutputRegisterSize size) {
    return sceGxmColorSurfaceInit(surface, fi->format, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                  size, WIDTH, HEIGHT, WIDTH, (void *)mem);
}

static void run_modes(const struct format_info *fi, SceGxmOutputRegisterSize size) {
    SceGxmColorSurface surface;
    const int init = init_surface(&surface, fi, size);
    PRINTF(init, "%s %s: init", fi->name, size_name(size));
    if (init < 0)
        return;
    for (unsigned int m = 0; m < sizeof(modes) / sizeof(modes[0]); m++) {
        const int set = sceGxmColorSurfaceSetGammaMode(&surface, modes[m]);
        const unsigned int mode = sceGxmColorSurfaceGetGammaMode(&surface);
        PRINTF(set, "%s %s: set gamma mode %04X", fi->name, size_name(size), modes[m]);
        PRINTF(mode, "%s %s: gamma mode after it", fi->name, size_name(size));
    }
}

static void run_draw(const struct draw_case *dc) {
    const struct format_info *fi = &formats[dc->format];
    char label[64];
    sceClibSnprintf(label, sizeof(label), "%s %s %s gamma %04X", fi->name, size_name(dc->size),
                    program_names[dc->program], dc->mode);

    fill(fi);
    SceGxmColorSurface surface;
    const int init = init_surface(&surface, fi, dc->size);
    PRINTF(init, "%s: init", label);
    if (init < 0)
        return;
    const int set = sceGxmColorSurfaceSetGammaMode(&surface, dc->mode);
    PRINTF(set, "%s: set gamma mode", label);
    if (set < 0 || programs[dc->program] == NULL)
        return;

    const int begin = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
    // The render result has the begin error when the scene didn't begin
    for (int c = 0; c < COLOR_COUNT && begin == 0; c++)
        render_rect(programs[dc->program], c * RECT_W, 0, (c + 1) * RECT_W, HEIGHT, 0.5f, colors[c]);
    const int render = render_end_surface();

    // Everything the case prints is read before the first print
    unsigned int drawn[COLOR_COUNT];
    int differ = 0;
    for (int c = 0; c < COLOR_COUNT; c++) {
        drawn[c] = read_pixel(fi, c * RECT_W + 1, 4);
        for (int y = 0; y < HEIGHT; y++) {
            for (int x = c * RECT_W; x < (c + 1) * RECT_W; x++)
                differ += read_pixel(fi, x, y) != drawn[c];
        }
    }
    int changed = 0;
    int reported = 0;
    unsigned int was[MAX_REPORTED], now[MAX_REPORTED];
    for (unsigned int k = 0; k < RELOAD_COUNT; k++) {
        const unsigned int value = read_pixel(fi, RELOAD_X + k % RELOAD_W, k / RELOAD_W);
        const unsigned int old = filled_reload_pixel(fi, k);
        if (value == old)
            continue;
        changed++;
        if (reported < MAX_REPORTED) {
            was[reported] = old;
            now[reported] = value;
            reported++;
        }
    }

    PRINTF(render, "%s: render", label);
    for (int c = 0; c < COLOR_COUNT; c++)
        PRINTF(drawn[c], "%s: pixel (%d, 4) of %08X", label, c * RECT_W + 1, colors[c]);
    PRINTF(differ, "%s: drawn pixels unlike their rectangle's printed pixel", label);
    PRINTF(changed, "%s: undrawn pixels changed, of %d", label, RELOAD_COUNT);
    for (int i = 0; i < reported; i++)
        PRINTF(now[i], "%s: undrawn pixel was %08X", label, was[i]);
}

int main(void) {
    PRINT("SCE_GXM_COLOR_SURFACE_GAMMA_NONE", SCE_GXM_COLOR_SURFACE_GAMMA_NONE);
    PRINT("SCE_GXM_COLOR_SURFACE_GAMMA_R", SCE_GXM_COLOR_SURFACE_GAMMA_R);
    PRINT("SCE_GXM_COLOR_SURFACE_GAMMA_GR", SCE_GXM_COLOR_SURFACE_GAMMA_GR);
    PRINT("SCE_GXM_COLOR_SURFACE_GAMMA_BGR", SCE_GXM_COLOR_SURFACE_GAMMA_BGR);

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

    for (int p = 0; p < PROGRAM_COUNT; p++) {
        error = 0;
        programs[p] = render_color_program_output(NULL, program_outputs[p], &error);
        PRINTF(error, "make the %s color program", program_names[p]);
    }

    for (int f = 0; f < FORMAT_COUNT; f++) {
        run_modes(&formats[f], S32);
        if (formats[f].wide)
            run_modes(&formats[f], S64);
    }

    for (unsigned int d = 0; d < sizeof(draws) / sizeof(draws[0]); d++)
        run_draw(&draws[d]);

    test_exit();
    return 0;
}
