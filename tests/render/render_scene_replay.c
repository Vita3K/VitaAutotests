// Checks a scene of many overlapping draws with mixed depth and stencil state. The draws come from a
// fixed pseudo random sequence that the comments below spell out, so every run builds the same scenes.
//
// The render target is 128 by 128 pixels without multisampling. The color surface is linear A8B8G8R8
// with a 32 bit output register and SCE_GXM_COLOR_SURFACE_SCALE_NONE. The depth stencil surface is a
// linear S8D24 surface as wide as the color surface, with force load and force store enabled, a
// background depth of 1 and a background stencil of 0x10. Each surface is at the base of its own
// 256 KiB USER_RW_UNCACHE block.
//
// The sequence: s = s * 1664525 + 1013904223, and each draw of a value takes s >> 8. Word i of a fill
// is (i * 2654435761) ^ (seed * 0x9E3779B9) ^ (i >> 7). The test does this:
// - Fill the color block with seed 1 and the depth block with seed 2, then run scene 1 and scene 2.
// - Fill the color block with seed 3 and the depth block with seed 4, then run scene 3.
// Scene n sets s to n and draws 30 draws, each of 2 flat triangles at depths of 24 bit fractions, so
// the stored depth of a triangle is its depth times 2^24. Scene 2 draws over what scene 1 stored, and
// scene 3 draws over the fill. A pixel that no draw covers keeps the word it had before the scene.
// Each draw takes values in this order:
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
// - the program, by the value % 100: below 8 and not a repeat the discarding program, which discards
//   every fragment, below 23 the color program with a color mask of NONE, else the color program.
// - the color, by the value % 16: red 0xFF when bit 0 is set, green for bit 1, blue for bit 2, alpha
//   for bit 3, each 0 otherwise.
// - for a draw that isn't a repeat, the triangles: a centre cx = the value % (128 * 16) and
//   cy = the next value % (128 * 16), and a size sz = 64 + the next value % 320, then for each of the
//   6 vertices x = cx + the value % sz - sz / 2, y = cy + the next value % sz - sz / 2, both clamped
//   to 0 to 128 * 16 and in 1/16 of a pixel. Then for each triangle the depth z = the next value /
//   2^24.
// The same depth and stencil state is set for both faces. Cull mode and two sided mode are the ones
// render_begin_surface() sets.
//
// After each scene the test prints, for bands of 16 rows of each surface, a hash of the words of the
// band: h = 0x811C9DC5, then for each word h = (h ^ word) * 16777619.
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

enum { PROGRAM_COLOR, PROGRAM_NO_COLOR, PROGRAM_DISCARD, PROGRAM_COUNT };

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
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *programs[PROGRAM_COUNT];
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
    const int created = render_create_target(TARGET, TARGET, &target);
    PRINT("1x: create the render target", created);
    const SceGxmOutputRegisterFormat output = SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4;
    int color = 0, no_color = 0, discard = 0;
    programs[PROGRAM_COLOR] = render_color_program_output(NULL, output, &color);
    programs[PROGRAM_NO_COLOR] = render_color_program_output(&masked, output, &no_color);
    programs[PROGRAM_DISCARD] = render_discard_program_output(NULL, output, &discard);
    PRINT("1x: create the color program", color);
    PRINT("1x: create the masked color program", no_color);
    PRINT("1x: create the discard program", discard);
    if (created < 0 || color < 0 || no_color < 0 || discard < 0)
        test_exit();
}

static int setup_surfaces(SceGxmColorSurface *color, SceGxmDepthStencilSurface *depth) {
    const int c = sceGxmColorSurfaceInit(color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                         SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, TARGET,
                                         TARGET, TARGET, color_mem);
    if (c < 0)
        return c;
    const int d = sceGxmDepthStencilSurfaceInit(depth, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                                SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, TARGET, depth_mem, NULL);
    if (d < 0)
        return d;
    sceGxmDepthStencilSurfaceSetBackgroundDepth(depth, 1.0f);
    sceGxmDepthStencilSurfaceSetBackgroundStencil(depth, 0x10);
    sceGxmDepthStencilSurfaceSetForceLoadMode(depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    return 0;
}

static int clamp_position(int v) {
    return v < 0 ? 0 : v > TARGET * 16 ? TARGET * 16 : v;
}

// Draws the 30 draws of a scene from the sequence
static void draw_scene(void) {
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
        render_colored(programs[program], SCE_GXM_PRIMITIVE_TRIANGLES, vertices, 6);
        last_discard = program == PROGRAM_DISCARD;
    }
}

// The hash of the words of the band of BAND rows from row y0
static unsigned int hash_band(const unsigned int *mem, unsigned int y0) {
    const volatile unsigned int *words = mem;
    unsigned int h = 0x811C9DC5u;
    for (unsigned int y = y0; y < y0 + BAND; y++)
        for (unsigned int x = 0; x < TARGET; x++)
            h = (h ^ words[y * TARGET + x]) * 16777619u;
    return h;
}

static void report(int scene) {
    for (unsigned int y = 0; y < TARGET; y += BAND)
        PRINTF(hash_band(color_mem, y), "scene %d: color rows %3u to %3u", scene, y, y + BAND - 1);
    for (unsigned int y = 0; y < TARGET; y += BAND)
        PRINTF(hash_band(depth_mem, y), "scene %d: depth rows %3u to %3u", scene, y, y + BAND - 1);
}

static int run_scene(int scene) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    const int init = setup_surfaces(&color, &depth);
    PRINTF(init, "scene %d: set up the surfaces", scene);
    if (init < 0)
        return init;
    state = (unsigned int)scene;
    const int begin = render_begin_surface(target, NULL, &color, &depth, TARGET, TARGET);
    PRINTF(begin, "scene %d: begin scene", scene);
    if (begin < 0) {
        // The end clears the error the failed begin latched, so later scenes report their own
        render_end_surface();
        return begin;
    }
    draw_scene();
    const int result = render_end_surface();
    PRINTF(result, "scene %d: render", scene);
    if (result < 0)
        return result;
    report(scene);
    return 0;
}

int main(void) {
    const int init = render_init();
    PRINT("set up rendering", init);
    if (init < 0)
        test_exit();
    setup();
    fill_words(color_mem, 1);
    fill_words(depth_mem, 2);
    if (run_scene(1) < 0 || run_scene(2) < 0)
        test_exit();
    fill_words(color_mem, 3);
    fill_words(depth_mem, 4);
    run_scene(3);
    test_exit();
    return 0;
}
