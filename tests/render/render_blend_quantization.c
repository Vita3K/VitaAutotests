// Whether blending inside one scene works on the 8 bit values of the fragment output or on values
// already cut to the bits of the surface format, and how a value loaded from memory is widened. The
// surface is linear, 64 by 32 pixels with a stride of 64, 32 bit output, dithering off, at the base
// of a USER_RW_UNCACHE block. For A8B8G8R8, U5U6U5_BGR, U4U4U4U4_ABGR and U1U5U5U5_ABGR, the parts:
// - add: an opaque black rectangle over the surface, then N rectangles of 0x00210604 added (one
//   times the source plus one times the destination), all in one scene, and the same with each
//   rectangle in a scene of its own, for N of 1, 2, 4, 8 and 16
// - alpha: the same with 0x40FFC080 blended by its alpha over the destination, alpha kept
// And for the 16 bit formats:
// - widen: memory filled with each channel of pixel x set to x, cut to the bits of the channel, then
//   one scene that adds half of one step of each channel to every pixel (4 for 5 bit channels, 2 for
//   6 bit and 8 for 4 bit). A channel moves to the next value only if the low bits it gets when
//   widened to 8 bits are at least half a step.
// - add nothing: the same scene adding 0
// Each format prints the init result of its surface, and each part prints pixel (0, 0), or the first
// row, and how many pixels or rows match it.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 64
#define HEIGHT 32
#define BLOCK_SIZE (64 * 1024)
#define BLACK 0xFF000000u
#define ADDED 0x00210604u
#define ALPHA 0x40FFC080u

#define F(name) SCE_GXM_BLEND_FACTOR_##name
#define FN(name) SCE_GXM_BLEND_FUNC_##name

struct format_case {
    const char *name;
    SceGxmColorFormat format;
    unsigned int bytes_per_pixel;
    // Bits of R, G, B and A, from the lowest bits of a pixel up
    unsigned char bits[4];
    // What widen adds, 0 to skip it
    unsigned int widen_color;
};

static const struct format_case formats[] = {
    { "A8B8G8R8", SCE_GXM_COLOR_FORMAT_A8B8G8R8, 4, { 8, 8, 8, 8 }, 0 },
    { "U5U6U5_BGR", SCE_GXM_COLOR_FORMAT_U5U6U5_BGR, 2, { 5, 6, 5, 0 }, 0x00040204 },
    { "U4U4U4U4_ABGR", SCE_GXM_COLOR_FORMAT_U4U4U4U4_ABGR, 2, { 4, 4, 4, 4 }, 0x08080808 },
    { "U1U5U5U5_ABGR", SCE_GXM_COLOR_FORMAT_U1U5U5U5_ABGR, 2, { 5, 5, 5, 1 }, 0x00040404 },
};

static const int counts[] = { 1, 2, 4, 8, 16 };

static volatile unsigned int *mem;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *opaque, *add, *alpha;

static unsigned int pixel(const struct format_case *fc, int x, int y) {
    const unsigned int offset = (y * WIDTH + x) * fc->bytes_per_pixel;
    const unsigned int word = mem[offset / 4];
    return fc->bytes_per_pixel == 2 ? (word >> ((offset % 4) * 8)) & 0xFFFF : word;
}

static int count_like_first(const struct format_case *fc) {
    int same = 0;
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++)
            same += pixel(fc, x, y) == pixel(fc, 0, 0);
    return same;
}

// Makes the surface of fc over the memory, with dithering off, and returns the first error
static int init_surface(SceGxmColorSurface *surface, const struct format_case *fc) {
    const int init = sceGxmColorSurfaceInit(surface, fc->format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                            WIDTH, HEIGHT, WIDTH, (void *)mem);
    if (init < 0)
        return init;
    return sceGxmColorSurfaceSetDitherMode(surface, SCE_GXM_COLOR_SURFACE_DITHER_DISABLED);
}

// Draws black, then count rectangles of color with program, in one scene or a scene each
static void run_blends(const struct format_case *fc, SceGxmColorSurface *surface, const char *part,
                       SceGxmFragmentProgram *program, unsigned int color) {
    for (unsigned int c = 0; c < sizeof(counts) / sizeof(counts[0]); c++) {
        for (int separate = 0; separate < 2; separate++) {
            int result = 0;
            render_begin_surface(target, NULL, surface, NULL, WIDTH, HEIGHT);
            render_rect(opaque, 0, 0, WIDTH, HEIGHT, 0.5f, BLACK);
            for (int i = 0; i < counts[c]; i++) {
                if (separate) {
                    result |= render_end_surface();
                    render_begin_surface(target, NULL, surface, NULL, WIDTH, HEIGHT);
                }
                render_rect(program, 0, 0, WIDTH, HEIGHT, 0.5f, color);
            }
            result |= render_end_surface();
            const char *how = separate ? "a scene each" : "one scene";
            PRINTF(result, "%s %s %d, %s: render", fc->name, part, counts[c], how);
            PRINTF(pixel(fc, 0, 0), "%s %s %d, %s: pixel (0, 0)", fc->name, part, counts[c], how);
            PRINTF(count_like_first(fc), "%s %s %d, %s: pixels like it", fc->name, part, counts[c], how);
        }
    }
}

// Each channel of pixel x is x, cut to the bits of the channel
static unsigned int widen_value(const struct format_case *fc, int x) {
    unsigned int value = 0, shift = 0;
    for (int ch = 0; ch < 4; ch++) {
        const unsigned int bits = fc->bits[ch];
        value |= ((unsigned int)x & ((1u << bits) - 1)) << shift;
        shift += bits;
    }
    return value;
}

static void fill_widen(const struct format_case *fc) {
    for (unsigned int i = 0; i < BLOCK_SIZE / 4; i++)
        mem[i] = 0x5A5A5A5A;
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x += 2) {
            mem[(y * WIDTH + x) / 2] = widen_value(fc, x) | (widen_value(fc, x + 1) << 16);
        }
    }
}

static void run_widen(const struct format_case *fc, SceGxmColorSurface *surface, unsigned int color,
                      const char *part) {
    fill_widen(fc);
    render_begin_surface(target, NULL, surface, NULL, WIDTH, HEIGHT);
    render_rect(add, 0, 0, WIDTH, HEIGHT, 0.5f, color);
    PRINTF(render_end_surface(), "%s %s: render", fc->name, part);
    int changed = 0;
    for (int x = 0; x < WIDTH; x += 2) {
        const unsigned int now = pixel(fc, x, 0) | (pixel(fc, x + 1, 0) << 16);
        const unsigned int was = widen_value(fc, x) | (widen_value(fc, x + 1) << 16);
        changed += now != was;
        PRINTF(now, "%s %s: pixels %d and %d, were %08X", fc->name, part, x, x + 1, was);
    }
    int rows = 0;
    for (int y = 0; y < HEIGHT; y++) {
        int same = 1;
        for (int x = 0; x < WIDTH; x++)
            same &= pixel(fc, x, y) == pixel(fc, x, 0);
        rows += same;
    }
    PRINTF(changed, "%s %s: pixel pairs changed in row 0", fc->name, part);
    PRINTF(rows, "%s %s: rows like row 0", fc->name, part);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    const int target_result = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("make the render target", target_result);
    int error = 0;
    mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("make the surface memory", error);
    if (target_result < 0 || mem == NULL)
        test_exit();

    static const SceGxmBlendInfo add_info = { SCE_GXM_COLOR_MASK_ALL, FN(ADD), FN(ADD), F(ONE), F(ONE), F(ONE),
                                              F(ONE) };
    static const SceGxmBlendInfo alpha_info = { SCE_GXM_COLOR_MASK_ALL, FN(ADD),  FN(ADD), F(SRC_ALPHA),
                                                F(ONE_MINUS_SRC_ALPHA), F(ZERO), F(ONE) };
    opaque = render_color_program(NULL);
    add = render_color_program(&add_info);
    alpha = render_color_program(&alpha_info);
    PRINT("make the programs", opaque == NULL || add == NULL || alpha == NULL ? -1 : 0);
    if (opaque == NULL || add == NULL || alpha == NULL)
        test_exit();

    for (unsigned int f = 0; f < sizeof(formats) / sizeof(formats[0]); f++) {
        const struct format_case *fc = &formats[f];
        SceGxmColorSurface surface;
        const int init = init_surface(&surface, fc);
        PRINTF(init, "%s: init", fc->name);
        if (init < 0)
            continue;
        run_blends(fc, &surface, "add", add, ADDED);
        run_blends(fc, &surface, "alpha", alpha, ALPHA);
        if (fc->widen_color != 0) {
            run_widen(fc, &surface, fc->widen_color, "widen");
            run_widen(fc, &surface, 0, "add nothing");
        }
    }

    test_exit();
    return 0;
}
