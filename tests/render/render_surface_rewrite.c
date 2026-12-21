// Which pixels of a color surface the GPU writes back. The surface is linear, 128 by 64 pixels (4 by
// 2 tiles of 32 by 32) with a stride of 128, at the base of a 128 KiB USER_RW_UNCACHE block that holds
// 0x5A everywhere else. Before each scene every pixel gets a value from a list: NaN payloads, -0 and
// denormals for the float formats, exponents that aren't the smallest for SE5M9M9M9, low bits of 10
// bit channels, and every channel value for the 8, 6, 5 and 4 bit formats. A value the GPU
// writes back unchanged can't tell a skipped write from a rewrite, so only a format with values that
// change in keep all answers which pixels are written. The texture copy shows which values a sampled
// texture changes, which a reload of the surface may or may not share. The gamma formats take the
// first gamma mode value of 0x1000, 0x2000 and 0x3000 that the surface accepts, and a format that
// takes none of them stops there. The scenes of each format:
// - empty: no draws
// - one tile: a gray rectangle from (4, 4) to (12, 12), inside tile (0, 0)
// - two tiles: the same, and one from (68, 36) to (76, 44), inside tile (2, 1)
// - keep all: one draw over the whole surface whose blending keeps the destination (zero times the
//   source plus one times the destination), which shows whether a pixel that goes through the
//   blending and back to memory changes
// - masked all: one draw over the whole surface with every channel masked out
// - texture copy: the values sampled as a texture of the same format onto a second surface, which
//   shows whether a value changes when it goes through a texture and the surface. U8U8_GR with gamma
//   skips it, since a few of its pixels come out different from run to run.
// A format whose blending programs can't be made skips keep all and masked all. For each scene: how
// many pixels changed under the rectangles, in the rest of the tiles they touch, and everywhere
// else, the bytes changed past the surface, and the first pixels outside the rectangles that changed
// from each value, as the old value in the label and the new one as the value. The one tile scene
// also prints the drawn pixel (4, 4), as its two words for the 64 bit formats.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 128
#define HEIGHT 64
#define TILE 32
#define BLOCK_SIZE (128 * 1024)
#define TAIL_BYTES 4096
#define FILL_WORD 0x5A5A5A5Au
#define FILL_BYTE 0x5A
#define GRAY 0xFF808080u
// The most changed pixels printed for each scene
#define MAX_REPORTED 6

#define F(name) SCE_GXM_BLEND_FACTOR_##name
#define FN(name) SCE_GXM_BLEND_FUNC_##name

static const unsigned int half_values[] = {
    0x7E01, 0x7C01, 0xFC00, 0x8000, 0x0001, 0x03FF, 0x7BFF, 0x3C00, 0xFFFF, 0x7D55, 0x3555, 0x0400, 0x8001,
};

static const unsigned int float_values[] = {
    0x7FC00001, 0x7F800001, 0x80000000, 0x00000001, 0x007FFFFF, 0xFF800000,
    0x3F800000, 0x7F7FFFFF, 0xFFFFFFFF, 0x3EAAAAAB, 0x00800000,
};

// Exponent in bits 27 to 31, three 9 bit mantissas from bit 0
#define SE5M9(e, r, g, b) (((unsigned int)(e) << 27) | (r) | ((g) << 9) | ((b) << 18))
static const unsigned int se5m9_values[] = {
    SE5M9(16, 1, 1, 1), SE5M9(31, 0, 0, 0),     SE5M9(31, 511, 511, 511), SE5M9(0, 1, 0, 0),
    SE5M9(20, 3, 0, 1), SE5M9(15, 256, 2, 1), 0x5A5A5A5A,                 SE5M9(24, 0, 511, 0),
};

static const unsigned int u10_values[] = {
    0x00000001, 0x000FFC01, 0x40100401, 0xC0000003, 0x3FFFFFFF, 0x80200802, 0x5A5A5A5A,
};

enum values_kind {
    VALUES_EVERY_BYTE, // 32 bit pixels, each byte a different sequence
    VALUES_EVERY_HALF, // 16 bit pixels, spread over all values
    VALUES_HALVES,     // half_values, one a 16 bit component
    VALUES_WORDS,      // a list of 32 bit words
};

struct format_case {
    const char *name;
    SceGxmColorFormat format;
    SceGxmOutputRegisterSize size;
    SceGxmOutputRegisterFormat output;
    unsigned int bytes_per_pixel;
    unsigned int gamma;
    unsigned int dither;
    SceGxmTextureFormat texture_format;
    unsigned int texture_gamma;
    enum values_kind kind;
    const unsigned int *words;
    unsigned int word_count;
    // Skips the texture copy, whose result isn't the same on every run for this format
    int no_copy;
};

#define LIST(a) a, sizeof(a) / sizeof(a[0])
#define S32 SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT
#define S64 SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT
#define O(name) SCE_GXM_OUTPUT_REGISTER_FORMAT_##name
#define C(name) SCE_GXM_COLOR_FORMAT_##name
#define T(name) SCE_GXM_TEXTURE_FORMAT_##name

static const struct format_case formats[] = {
    { "A8B8G8R8", C(A8B8G8R8), S32, O(UCHAR4), 4, 0, 0, T(A8B8G8R8), 0, VALUES_EVERY_BYTE, NULL, 0, 0 },
    { "A8B8G8R8 gamma", C(A8B8G8R8), S32, O(UCHAR4), 4, 1, 0, T(A8B8G8R8),
      SCE_GXM_TEXTURE_GAMMA_BGR, VALUES_EVERY_BYTE, NULL, 0, 0 },
    { "U8U8_GR gamma", C(U8U8_GR), S32, O(UCHAR4), 2, 1, 0, T(U8U8_GR), SCE_GXM_TEXTURE_GAMMA_GR, VALUES_EVERY_HALF,
      NULL, 0, 1 },
    { "U5U6U5_BGR", C(U5U6U5_BGR), S32, O(UCHAR4), 2, 0, 0, T(U5U6U5_BGR), 0, VALUES_EVERY_HALF, NULL, 0, 0 },
    { "U5U6U5_BGR dither", C(U5U6U5_BGR), S32, O(UCHAR4), 2, 0, SCE_GXM_COLOR_SURFACE_DITHER_ENABLED, T(U5U6U5_BGR),
      0, VALUES_EVERY_HALF, NULL, 0, 0 },
    { "U4U4U4U4_ABGR dither", C(U4U4U4U4_ABGR), S32, O(UCHAR4), 2, 0, SCE_GXM_COLOR_SURFACE_DITHER_ENABLED,
      T(U4U4U4U4_ABGR), 0, VALUES_EVERY_HALF, NULL, 0, 0 },
    { "F16F16F16F16_ABGR", C(F16F16F16F16_ABGR), S64, O(HALF4), 8, 0, 0, T(F16F16F16F16_ABGR), 0, VALUES_HALVES,
      NULL, 0, 0 },
    { "F16F16_GR", C(F16F16_GR), S32, O(HALF2), 4, 0, 0, T(F16F16_GR), 0, VALUES_HALVES, NULL, 0, 0 },
    { "F32_R", C(F32_R), S32, O(FLOAT), 4, 0, 0, T(F32_R), 0, VALUES_WORDS, LIST(float_values), 0 },
    { "SE5M9M9M9_BGR 32 bit", C(SE5M9M9M9_BGR), S32, O(HALF4), 4, 0, 0, T(SE5M9M9M9_BGR), 0, VALUES_WORDS,
      LIST(se5m9_values), 0 },
    { "SE5M9M9M9_BGR 64 bit", C(SE5M9M9M9_BGR), S64, O(HALF4), 4, 0, 0, T(SE5M9M9M9_BGR), 0, VALUES_WORDS,
      LIST(se5m9_values), 0 },
    { "U2U10U10U10_ABGR 64 bit", C(U2U10U10U10_ABGR), S64, O(HALF4), 4, 0, 0, T(U2U10U10U10_ABGR), 0,
      VALUES_WORDS, LIST(u10_values), 0 },
};

struct rect {
    int x0, y0, x1, y1;
};

enum scene_kind { SCENE_EMPTY, SCENE_ONE_TILE, SCENE_TWO_TILES, SCENE_KEEP_ALL, SCENE_MASKED_ALL, SCENE_COUNT };

static const char *const scene_names[SCENE_COUNT] = { "empty", "one tile", "two tiles", "keep all", "masked all" };
static const struct rect rects[2] = { { 4, 4, 12, 12 }, { 68, 36, 76, 44 } };

static volatile unsigned int *source_mem, *copy_mem;
static SceGxmRenderTarget *target;

// The 32 bit word at word index i of a surface of fc, which holds two pixels for 16 bit formats
static unsigned int value_word(const struct format_case *fc, unsigned int i) {
    switch (fc->kind) {
    case VALUES_EVERY_BYTE:
        return (i & 0xFF) | (((i * 3 + 1) & 0xFF) << 8) | (((i * 5 + 2) & 0xFF) << 16) | (((i * 7 + 3) & 0xFF) << 24);
    case VALUES_EVERY_HALF: {
        const unsigned int a = (2 * i * 0x9E37u + (i >> 6) * 0x3141u) & 0xFFFF;
        const unsigned int b = ((2 * i + 1) * 0x9E37u + (i >> 6) * 0x3141u) & 0xFFFF;
        return a | (b << 16);
    }
    case VALUES_HALVES: {
        const unsigned int count = sizeof(half_values) / sizeof(half_values[0]);
        return half_values[(2 * i) % count] | (half_values[(2 * i + 1) % count] << 16);
    }
    case VALUES_WORDS:
        return fc->words[i % fc->word_count];
    }
    return 0;
}

static unsigned int surface_bytes(const struct format_case *fc) {
    return WIDTH * HEIGHT * fc->bytes_per_pixel;
}

static void fill(volatile unsigned int *mem, const struct format_case *fc) {
    const unsigned int words = surface_bytes(fc) / 4;
    for (unsigned int i = 0; i < BLOCK_SIZE / 4; i++) {
        mem[i] = i < words ? value_word(fc, i) : FILL_WORD;
    }
}

// The bytes of pixel (x, y), up to 8 of them, as two words
static void pixel_words(const volatile unsigned int *mem, const struct format_case *fc, int x, int y,
                        unsigned int out[2]) {
    const unsigned int offset = (y * WIDTH + x) * fc->bytes_per_pixel;
    out[1] = 0;
    if (fc->bytes_per_pixel == 2) {
        out[0] = (mem[offset / 4] >> ((offset % 4) * 8)) & 0xFFFF;
    } else {
        out[0] = mem[offset / 4];
        if (fc->bytes_per_pixel == 8)
            out[1] = mem[offset / 4 + 1];
    }
}

// The bytes fill() gave pixel (x, y), as pixel_words() reads them
static void filled_words(const struct format_case *fc, int x, int y, unsigned int out[2]) {
    const unsigned int offset = (y * WIDTH + x) * fc->bytes_per_pixel;
    out[1] = 0;
    if (fc->bytes_per_pixel == 2) {
        out[0] = (value_word(fc, offset / 4) >> ((offset % 4) * 8)) & 0xFFFF;
    } else {
        out[0] = value_word(fc, offset / 4);
        if (fc->bytes_per_pixel == 8)
            out[1] = value_word(fc, offset / 4 + 1);
    }
}

static int inside(const struct rect *r, int x, int y) {
    return x >= r->x0 && x < r->x1 && y >= r->y0 && y < r->y1;
}

static int same_tile(const struct rect *r, int x, int y) {
    return x / TILE == r->x0 / TILE && y / TILE == r->y0 / TILE;
}

// Compares what the GPU left in mem with the values fill() wrote, and prints it under label. The
// first count of rects are drawn ones, whose pixels and tiles are counted apart.
static void report(const char *label, const volatile unsigned int *mem, const struct format_case *fc,
                   const struct rect *drawn, int count) {
    int changed[3] = { 0 }, total[3] = { 0 };
    unsigned int reported_from[MAX_REPORTED][2];
    int reported = 0;
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            int where = 2;
            for (int r = 0; r < count; r++) {
                if (inside(&drawn[r], x, y))
                    where = 0;
                else if (where == 2 && same_tile(&drawn[r], x, y))
                    where = 1;
            }
            unsigned int now[2];
            pixel_words(mem, fc, x, y, now);
            unsigned int was[2];
            filled_words(fc, x, y, was);
            total[where]++;
            if (now[0] == was[0] && now[1] == was[1])
                continue;
            changed[where]++;
            if (where == 0 || reported == MAX_REPORTED)
                continue;
            int seen = 0;
            for (int i = 0; i < reported; i++)
                seen |= reported_from[i][0] == was[0] && reported_from[i][1] == was[1];
            if (seen)
                continue;
            reported_from[reported][0] = was[0];
            reported_from[reported][1] = was[1];
            reported++;
            if (fc->bytes_per_pixel == 8) {
                PRINTF(now[0], "%s %s: (%d, %d) was %08X %08X, low word", fc->name, label, x, y, was[0], was[1]);
                PRINTF(now[1], "%s %s: (%d, %d) was %08X %08X, high word", fc->name, label, x, y, was[0], was[1]);
            } else {
                PRINTF(now[0], "%s %s: (%d, %d) was %08X", fc->name, label, x, y, was[0]);
            }
        }
    }
    if (count > 0) {
        PRINTF(changed[0], "%s %s: changed under the rectangles, of %d", fc->name, label, total[0]);
        PRINTF(changed[1], "%s %s: changed in the rest of their tiles, of %d", fc->name, label, total[1]);
    }
    PRINTF(changed[2], "%s %s: changed elsewhere, of %d", fc->name, label, total[2]);
    int tail = 0;
    const volatile unsigned char *bytes = (const volatile unsigned char *)mem;
    for (unsigned int i = surface_bytes(fc); i < surface_bytes(fc) + TAIL_BYTES; i++)
        tail += bytes[i] != FILL_BYTE;
    PRINTF(tail, "%s %s: bytes changed past the surface", fc->name, label);
}

static int init_surface(SceGxmColorSurface *surface, const struct format_case *fc, volatile unsigned int *mem,
                        int print) {
    const int init = sceGxmColorSurfaceInit(surface, fc->format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, fc->size, WIDTH, HEIGHT, WIDTH,
                                            (void *)mem);
    if (print)
        PRINTF(init, "%s: init", fc->name);
    if (init < 0)
        return init;
    // The gamma mode values are tried in turn, and the first one that is taken stays
    if (fc->gamma) {
        static const unsigned int modes[] = { 0x1000, 0x2000, 0x3000 };
        int gamma = -1;
        for (unsigned int m = 0; m < sizeof(modes) / sizeof(modes[0]) && gamma < 0; m++) {
            gamma = sceGxmColorSurfaceSetGammaMode(surface, modes[m]);
            if (print)
                PRINTF(gamma, "%s: set gamma mode %04X", fc->name, modes[m]);
        }
        if (gamma < 0)
            return gamma;
        if (print)
            PRINTF(sceGxmColorSurfaceGetGammaMode(surface), "%s: gamma mode", fc->name);
    }
    if (fc->dither) {
        const int dither = sceGxmColorSurfaceSetDitherMode(surface, fc->dither);
        if (print)
            PRINTF(dither, "%s: set the dither mode", fc->name);
    }
    return 0;
}

static void run_format(const struct format_case *fc) {
    static const SceGxmBlendInfo keep = { SCE_GXM_COLOR_MASK_ALL, FN(ADD), FN(ADD), F(ZERO), F(ONE), F(ZERO), F(ONE) };
    static const SceGxmBlendInfo masked = { SCE_GXM_COLOR_MASK_NONE, FN(NONE), FN(NONE), F(ONE), F(ZERO), F(ONE),
                                            F(ZERO) };
    int error = 0;
    SceGxmFragmentProgram *draw = render_color_program_output(NULL, fc->output, &error);
    PRINTF(error, "%s: make the color program", fc->name);
    SceGxmFragmentProgram *keep_draw = render_color_program_output(&keep, fc->output, &error);
    PRINTF(error, "%s: make the keeping program", fc->name);
    SceGxmFragmentProgram *masked_draw = render_color_program_output(&masked, fc->output, &error);
    PRINTF(error, "%s: make the masked program", fc->name);
    SceGxmFragmentProgram *copy = render_texture_program_output(NULL, fc->output, &error);
    PRINTF(error, "%s: make the texture program", fc->name);
    if (draw == NULL || copy == NULL)
        return;

    SceGxmColorSurface surface;
    for (int scene = 0; scene < SCENE_COUNT; scene++) {
        if ((scene == SCENE_KEEP_ALL && keep_draw == NULL) || (scene == SCENE_MASKED_ALL && masked_draw == NULL))
            continue;
        fill(source_mem, fc);
        if (init_surface(&surface, fc, source_mem, scene == 0) < 0)
            return;
        render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
        int count = 0;
        if (scene == SCENE_ONE_TILE || scene == SCENE_TWO_TILES) {
            count = scene == SCENE_ONE_TILE ? 1 : 2;
            for (int r = 0; r < count; r++)
                render_rect(draw, rects[r].x0, rects[r].y0, rects[r].x1, rects[r].y1, 0.5f, GRAY);
        } else if (scene == SCENE_KEEP_ALL || scene == SCENE_MASKED_ALL) {
            render_rect(scene == SCENE_KEEP_ALL ? keep_draw : masked_draw, 0, 0, WIDTH, HEIGHT, 0.5f, GRAY);
        }
        PRINTF(render_end_surface(), "%s %s: render", fc->name, scene_names[scene]);
        if (scene == SCENE_ONE_TILE) {
            unsigned int now[2];
            pixel_words(source_mem, fc, rects[0].x0, rects[0].y0, now);
            if (fc->bytes_per_pixel == 8) {
                PRINTF(now[0], "%s %s: drawn pixel (4, 4), low word", fc->name, scene_names[scene]);
                PRINTF(now[1], "%s %s: drawn pixel (4, 4), high word", fc->name, scene_names[scene]);
            } else {
                PRINTF(now[0], "%s %s: drawn pixel (4, 4)", fc->name, scene_names[scene]);
            }
        }
        if (scene == SCENE_KEEP_ALL || scene == SCENE_MASKED_ALL)
            report(scene_names[scene], source_mem, fc, NULL, 0);
        else
            report(scene_names[scene], source_mem, fc, rects, count);
    }

    // The values sampled as a texture onto a second surface of the same format
    if (fc->no_copy)
        return;
    fill(source_mem, fc);
    for (unsigned int i = 0; i < BLOCK_SIZE / 4; i++)
        copy_mem[i] = FILL_WORD;
    if (init_surface(&surface, fc, copy_mem, 0) < 0)
        return;
    SceGxmTexture texture;
    const int texture_init = sceGxmTextureInitLinear(&texture, (void *)source_mem, fc->texture_format, WIDTH, HEIGHT, 0);
    PRINTF(texture_init, "%s: init the texture", fc->name);
    if (texture_init < 0)
        return;
    sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (fc->texture_gamma)
        PRINTF(sceGxmTextureSetGammaMode(&texture, fc->texture_gamma), "%s: set the texture gamma mode", fc->name);
    render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
    render_textured_rect(copy, &texture, 0, 0, WIDTH, HEIGHT, 0, 0, 1, 1);
    PRINTF(render_end_surface(), "%s texture copy: render", fc->name);
    report("texture copy", copy_mem, fc, NULL, 0);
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
    source_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("make the surface memory", error);
    copy_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("make the copy memory", error);
    if (source_mem == NULL || copy_mem == NULL)
        test_exit();

    for (unsigned int f = 0; f < sizeof(formats) / sizeof(formats[0]); f++)
        run_format(&formats[f]);

    test_exit();
    return 0;
}
