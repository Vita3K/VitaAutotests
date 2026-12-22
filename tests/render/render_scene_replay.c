// Checks a scene of many overlapping draws with mixed depth and stencil state, as a whole, so another
// renderer can replay it and compare every word. The draws come from a fixed pseudo random sequence
// that the comments below spell out, so a replay builds the same scenes.
//
// The render targets are 128 by 128 pixels, one with no multisampling and one with 4x. The color
// surface is linear A8B8G8R8 with a 32 bit output register and SCE_GXM_COLOR_SURFACE_SCALE_NONE, so
// the 4x surface holds a pixel per sample, 256 by 256. The depth stencil surface is a linear S8D24
// surface as wide as the color surface in samples, with no stencil data, so the stencil sits in the
// top byte of each depth word, force store enabled, a background depth of 1 and a background stencil
// of 0x10. Each surface is at the base of its own 256 KiB USER_RW_UNCACHE block.
//
// The sequence: s = s * 1664525 + 1013904223, and each draw of a value takes s >> 8. Word i of a fill
// is (i * 2654435761) ^ (seed * 0x9E3779B9) ^ (i >> 7). For each mode, 1x then 4x:
// - Fill the color block with seed 1 and the depth block with seed 2, then scene 1 with force load
//   disabled.
// - Scene 2 with force load enabled, over what scene 1 stored.
// - Fill the color block with seed 3 and the depth block with seed 4, then scene 3 with force load
//   enabled.
// Each scene sets s to 16 * mode + scene, mode 0 for 1x and 1 for 4x, and draws 30 draws, each of 2
// flat triangles at depths of 24 bit fractions, so the stored depth of a triangle is its depth times
// 2^24 (render_depth_encode). Each draw takes values in this order:
// - repeat: the value % 100 < 15, for a draw after one that isn't discarding. A repeat draws the
//   triangles of the draw before it again, with the depth test EQUAL and depth writes off.
// - the depth function: one of NEVER, LESS, EQUAL, LESS_EQUAL, GREATER, NOT_EQUAL, GREATER_EQUAL and
//   ALWAYS by the value % 8, then LESS_EQUAL instead when the next value is odd. Not taken by repeats.
// - depth writes: on when the value % 4 isn't 0. Not taken by repeats.
// - the stencil function, by the value % 8 in the same order as the depth functions, then the
//   stencil fail, depth fail and depth pass operations, each by the value % 8 in the order KEEP,
//   ZERO, REPLACE, INCR, DECR, INVERT, INCR_WRAP and DECR_WRAP.
// - the stencil reference, the value & 0xFF.
// - the compare mask: 0xFF when the value is odd, else the next value & 0xFF. Then the write mask
//   the same way.
// - the program, by the value % 100: below 8 and not a repeat the discarding program discard_f (see
//   common/shaders/README.md), below 23 the color program with a color mask of NONE, else the color
//   program.
// - the color, by the value % 16: red 0xFF when bit 0 is set, green for bit 1, blue for bit 2, alpha
//   for bit 3, each 0 otherwise.
// - for a draw that isn't a repeat, the triangles: a centre cx = the value % (128 * 16) and
//   cy = the next value % (128 * 16), and a size sz = 64 + the next value % 320, then for each of the
//   6 vertices x = cx + the value % sz - sz / 2, y = cy + the next value % sz - sz / 2, both clamped
//   to 0 to 128 * 16 and in 1/16 of a pixel. Then for each triangle the depth z = the next value /
//   2^24.
// The same depth and stencil state is set for both faces. Cull mode and two sided mode are the ones
// of render_begin_surface().
//
// After each scene the test prints, for bands of 16 rows of each surface, a hash of the words of the
// band: h = 0x811C9DC5, then for each word h = (h ^ word) * 16777619. On the 4x color surface the hash
// leaves out the words of sample 0, at even x and y. Where a draw covers some samples of a pixel but
// not sample 0, that word sometimes holds another word than the one the scene loaded, often the word
// of another address of the block, and a different one from run to run.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define TARGET 128
#define BLOCK_BYTES (256 * 1024)
#define BLOCK_WORDS (BLOCK_BYTES / 4)
#define DRAWS 30
#define BAND 16

enum { MODE_1X, MODE_4X, MODE_COUNT };
enum { PROGRAM_COLOR, PROGRAM_NO_COLOR, PROGRAM_DISCARD, PROGRAM_COUNT };

static const SceGxmMultisampleMode modes[MODE_COUNT] = { SCE_GXM_MULTISAMPLE_NONE, SCE_GXM_MULTISAMPLE_4X };
static const char *const mode_names[MODE_COUNT] = { "1x", "4x" };
// The surfaces' width and height in samples
static const unsigned int sizes[MODE_COUNT] = { TARGET, 2 * TARGET };

static const SceGxmDepthFunc depth_funcs[8] = {
    SCE_GXM_DEPTH_FUNC_NEVER,      SCE_GXM_DEPTH_FUNC_LESS,    SCE_GXM_DEPTH_FUNC_EQUAL,
    SCE_GXM_DEPTH_FUNC_LESS_EQUAL, SCE_GXM_DEPTH_FUNC_GREATER, SCE_GXM_DEPTH_FUNC_NOT_EQUAL,
    SCE_GXM_DEPTH_FUNC_GREATER_EQUAL, SCE_GXM_DEPTH_FUNC_ALWAYS,
};
static const SceGxmStencilFunc stencil_funcs[8] = {
    SCE_GXM_STENCIL_FUNC_NEVER,         SCE_GXM_STENCIL_FUNC_LESS,    SCE_GXM_STENCIL_FUNC_EQUAL,
    SCE_GXM_STENCIL_FUNC_LESS_EQUAL,    SCE_GXM_STENCIL_FUNC_GREATER, SCE_GXM_STENCIL_FUNC_NOT_EQUAL,
    SCE_GXM_STENCIL_FUNC_GREATER_EQUAL, SCE_GXM_STENCIL_FUNC_ALWAYS,
};
static const SceGxmStencilOp stencil_ops[8] = {
    SCE_GXM_STENCIL_OP_KEEP,   SCE_GXM_STENCIL_OP_ZERO,      SCE_GXM_STENCIL_OP_REPLACE,   SCE_GXM_STENCIL_OP_INCR,
    SCE_GXM_STENCIL_OP_DECR,   SCE_GXM_STENCIL_OP_INVERT,    SCE_GXM_STENCIL_OP_INCR_WRAP, SCE_GXM_STENCIL_OP_DECR_WRAP,
};

static unsigned int *color_mem;
static unsigned int *depth_mem;
static SceGxmRenderTarget *targets[MODE_COUNT];
static SceGxmFragmentProgram *programs[MODE_COUNT][PROGRAM_COUNT];
static unsigned int state;

static unsigned int next(void) {
    state = state * 1664525u + 1013904223u;
    return state >> 8;
}

static void fill_words(unsigned int *mem, unsigned int seed) {
    volatile unsigned int *words = mem;
    for (unsigned int i = 0; i < BLOCK_WORDS; i++)
        words[i] = (i * 2654435761u) ^ (seed * 0x9E3779B9u) ^ (i >> 7);
}

static void setup(void) {
    int error = 0;
    color_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the color memory", error);
    depth_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the depth memory", error);
    if (color_mem == NULL || depth_mem == NULL)
        test_exit();
#define FN(x) SCE_GXM_BLEND_FUNC_##x
#define F(x) SCE_GXM_BLEND_FACTOR_##x
    static const SceGxmBlendInfo masked = { SCE_GXM_COLOR_MASK_NONE, FN(NONE), FN(NONE), F(ONE), F(ZERO), F(ONE),
                                            F(ZERO) };
#undef FN
#undef F
    for (int m = 0; m < MODE_COUNT; m++) {
        const int created = render_create_target_multisample(TARGET, TARGET, modes[m], &targets[m]);
        PRINTF(created, "%s: create the render target", mode_names[m]);
        int color = 0, no_color = 0, discard = 0;
        programs[m][PROGRAM_COLOR] = render_color_program_multisample(NULL, modes[m], &color);
        programs[m][PROGRAM_NO_COLOR] = render_color_program_multisample(&masked, modes[m], &no_color);
        programs[m][PROGRAM_DISCARD] = render_discard_program_multisample(NULL, modes[m], &discard);
        PRINTF(color, "%s: create the color program", mode_names[m]);
        PRINTF(no_color, "%s: create the masked color program", mode_names[m]);
        PRINTF(discard, "%s: create the discard program", mode_names[m]);
        if (created < 0 || color < 0 || no_color < 0 || discard < 0)
            test_exit();
    }
}

static int setup_surfaces(int mode, int force_load, SceGxmColorSurface *color, SceGxmDepthStencilSurface *depth) {
    const unsigned int size = sizes[mode];
    const int c = sceGxmColorSurfaceInit(color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                         SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, size,
                                         size, size, color_mem);
    if (c < 0)
        return c;
    const int d = sceGxmDepthStencilSurfaceInit(depth, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                                SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, size, depth_mem, NULL);
    if (d < 0)
        return d;
    sceGxmDepthStencilSurfaceSetBackgroundDepth(depth, 1.0f);
    sceGxmDepthStencilSurfaceSetBackgroundStencil(depth, 0x10);
    sceGxmDepthStencilSurfaceSetForceLoadMode(depth, force_load ? SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED
                                                                : SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    return 0;
}

static int clamp_position(int v) {
    return v < 0 ? 0 : v > TARGET * 16 ? TARGET * 16 : v;
}

// Draws the 30 draws of a scene from the sequence
static void draw_scene(int mode) {
    render_color_vertex vertices[6];
    int last_discard = 1;
    for (int i = 0; i < DRAWS; i++) {
        const int repeat = !last_discard && next() % 100 < 15;
        SceGxmDepthFunc depth_func = SCE_GXM_DEPTH_FUNC_EQUAL;
        SceGxmDepthWriteMode depth_write = SCE_GXM_DEPTH_WRITE_DISABLED;
        if (!repeat) {
            depth_func = depth_funcs[next() % 8];
            if (next() % 2)
                depth_func = SCE_GXM_DEPTH_FUNC_LESS_EQUAL;
            depth_write = next() % 4 ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED;
        }
        const SceGxmStencilFunc stencil_func = stencil_funcs[next() % 8];
        const SceGxmStencilOp fail = stencil_ops[next() % 8];
        const SceGxmStencilOp depth_fail = stencil_ops[next() % 8];
        const SceGxmStencilOp pass = stencil_ops[next() % 8];
        const unsigned char ref = next() & 0xFF;
        const unsigned char compare_mask = next() % 2 ? 0xFF : next() & 0xFF;
        const unsigned char write_mask = next() % 2 ? 0xFF : next() & 0xFF;
        const unsigned int p = next() % 100;
        const int program = p < 8 && !repeat ? PROGRAM_DISCARD : p < 23 ? PROGRAM_NO_COLOR : PROGRAM_COLOR;
        const unsigned int bits = next() % 16;
        const unsigned int color = ((bits & 1) ? 0xFFu : 0) | ((bits & 2) ? 0xFF00u : 0) |
                                   ((bits & 4) ? 0xFF0000u : 0) | ((bits & 8) ? 0xFF000000u : 0);
        if (!repeat) {
            const int cx = (int)(next() % (TARGET * 16)), cy = (int)(next() % (TARGET * 16));
            const int sz = 64 + (int)(next() % 320);
            for (int v = 0; v < 6; v++) {
                const int x = clamp_position(cx + (int)(next() % (unsigned int)sz) - sz / 2);
                const int y = clamp_position(cy + (int)(next() % (unsigned int)sz) - sz / 2);
                vertices[v].x = (float)x / 16.0f;
                vertices[v].y = (float)y / 16.0f;
            }
            for (int t = 0; t < 2; t++) {
                const float z = (float)next() / 16777216.0f;
                for (int v = 0; v < 3; v++)
                    vertices[3 * t + v].z = z;
            }
        }
        for (int v = 0; v < 6; v++)
            vertices[v].color = color;
        sceGxmSetFrontDepthFunc(render_context, depth_func);
        sceGxmSetBackDepthFunc(render_context, depth_func);
        sceGxmSetFrontDepthWriteEnable(render_context, depth_write);
        sceGxmSetBackDepthWriteEnable(render_context, depth_write);
        sceGxmSetFrontStencilFunc(render_context, stencil_func, fail, depth_fail, pass, compare_mask, write_mask);
        sceGxmSetBackStencilFunc(render_context, stencil_func, fail, depth_fail, pass, compare_mask, write_mask);
        sceGxmSetFrontStencilRef(render_context, ref);
        sceGxmSetBackStencilRef(render_context, ref);
        render_colored(programs[mode][program], SCE_GXM_PRIMITIVE_TRIANGLES, vertices, 6);
        last_discard = program == PROGRAM_DISCARD;
    }
}

// The hash of a band of rows, without the words of sample 0 when skip_sample0
static unsigned int hash_band(const unsigned int *mem, unsigned int size, unsigned int y0, int skip_sample0) {
    const volatile unsigned int *words = mem;
    unsigned int h = 0x811C9DC5u;
    for (unsigned int y = y0; y < y0 + BAND; y++) {
        for (unsigned int x = 0; x < size; x++) {
            if (skip_sample0 && x % 2 == 0 && y % 2 == 0)
                continue;
            h = (h ^ words[y * size + x]) * 16777619u;
        }
    }
    return h;
}

static void report(int mode, int scene) {
    const unsigned int size = sizes[mode];
    for (unsigned int y = 0; y < size; y += BAND)
        PRINTF(hash_band(color_mem, size, y, mode == MODE_4X), "scene %d, %s: color rows %3u to %3u", scene,
               mode_names[mode], y, y + BAND - 1);
    for (unsigned int y = 0; y < size; y += BAND)
        PRINTF(hash_band(depth_mem, size, y, 0), "scene %d, %s: depth rows %3u to %3u", scene, mode_names[mode], y,
               y + BAND - 1);
}

static int run_scene(int mode, int scene, int force_load) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    const int init = setup_surfaces(mode, force_load, &color, &depth);
    PRINTF(init, "scene %d, %s: set up the surfaces", scene, mode_names[mode]);
    if (init < 0)
        return init;
    state = 16u * (unsigned int)mode + (unsigned int)scene;
    const int begin = render_begin_surface(targets[mode], NULL, &color, &depth, TARGET, TARGET);
    PRINTF(begin, "scene %d, %s: begin scene", scene, mode_names[mode]);
    if (begin < 0) {
        // The end clears the error the failed begin latched, so later scenes report their own
        render_end_surface();
        return begin;
    }
    draw_scene(mode);
    const int result = render_end_surface();
    PRINTF(result, "scene %d, %s: render", scene, mode_names[mode]);
    if (result < 0)
        return result;
    report(mode, scene);
    return 0;
}

int main(void) {
    const int init = render_init();
    PRINT("set up rendering", init);
    if (init < 0)
        test_exit();
    setup();
    for (int m = 0; m < MODE_COUNT; m++) {
        fill_words(color_mem, 1);
        fill_words(depth_mem, 2);
        if (run_scene(m, 1, 0) < 0 || run_scene(m, 2, 1) < 0)
            continue;
        fill_words(color_mem, 3);
        fill_words(depth_mem, 4);
        run_scene(m, 3, 1);
    }
    test_exit();
    return 0;
}
