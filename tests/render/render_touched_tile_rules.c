// Checks which draws make a scene write a tile of the color surface and, with force store, of the depth
// stencil surface: draws with the fragment program disabled, draws that fail the depth test, draws
// with depth and stencil writes off, draws with every color channel masked, and triangles that reach
// a tile without a pixel centre in it. The color surface is a linear SE5M9M9M9_BGR surface of 64 by
// 64 pixels with a stride of 64, a 64 bit output register and HALF4 output. Its block is filled with
// 0x80040201, a value the reload of a written back tile turns into 0x44020100, so every word of a
// written back tile changes. The depth stencil surface is a linear S8D24 surface of 64 by 64 samples
// with a stride of 64 and no stencil data, so the stencil sits in the top byte of each depth word,
// its block filled with 0x5A5A5A5A. Each is at the base of its own 64 KiB USER_RW_UNCACHE block. The depth stencil surface has force load disabled,
// force store enabled, a background depth of 1 and a background stencil of 0. The render target is
// 64 by 64, the color surface clip the whole surface.
//
// Each case fills both blocks, then runs one scene with no clear that draws one green
// shape at depth 0.25 with the stencil test always passing. Unless a case says otherwise the shape is
// the rectangle from (4, 4) to (20, 20), inside tile (0, 0). The cases, as fragment program, depth
// function, depth writes, stencil pass operation and color mask:
// - "control": enabled, ALWAYS, on, REPLACE with 0x42, all channels
// - "fragment program disabled": disabled for front and back faces, ALWAYS, on, REPLACE with 0x42
// - "fragment program disabled, no depth or stencil writes": disabled, ALWAYS, off, KEEP
// - "depth test never": enabled, NEVER, on, REPLACE with 0x42
// - "no depth or stencil writes": enabled, ALWAYS, off, KEEP
// - "color masked": enabled, ALWAYS, on, REPLACE with 0x42, no channels
// - "triangle to x + y = s" for s of 56, 62, 63, 63.75, 64 and 64.5: as control, the triangle (4, 4),
//   (s - 4, 4), (4, s - 4). Its long edge is the line x + y = s, so its bounding box covers part of
//   tile (1, 1), from (32, 32), but the triangle itself reaches tile (1, 1) only from s of 64 on, at
//   its corner (32, 32), and holds no pixel centre there (the nearest is (32.5, 32.5), at a sum of 65).
// - "rectangle with no pixel centre": as control, the rectangle from (4.6, 4.6) to (4.9, 4.9)
//
// Each case prints its begin scene and render results. Then for the color surface and the depth
// stencil surface, each split into 4 tiles of 32 by 32 pixels from (32 x, 32 y): the number of
// changed words of each tile, and for a tile with any, the smallest and largest x and y of its
// changed words. For depth also the first 3 distinct changed values in order of first appearance,
// with how many words hold each, and the changed words of the depth block past the surface.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define PIXELS (SIZE * SIZE)
#define BLOCK_SIZE (64 * 1024)
#define BLOCK_WORDS (BLOCK_SIZE / 4)
#define COLOR_FILL_WORD 0x80040201u
#define DEPTH_FILL_WORD 0x5A5A5A5Au
#define GREEN 0xFF00FF00u
#define STENCIL_REF 0x42
#define TILE 32
#define TILES 4
#define MAX_VALUES 3

#define F(name) SCE_GXM_BLEND_FACTOR_##name
#define FN(name) SCE_GXM_BLEND_FUNC_##name

enum shape { SHAPE_RECT, SHAPE_TRIANGLE, SHAPE_TINY_RECT };

typedef struct store_case {
    const char *name;
    int program_enabled;
    SceGxmDepthFunc depth_func;
    int writes;
    int masked;
    enum shape shape;
    // The x + y of the long edge of a triangle
    float sum;
} store_case;

static const store_case cases[] = {
    { "control", 1, SCE_GXM_DEPTH_FUNC_ALWAYS, 1, 0, SHAPE_RECT, 0 },
    { "fragment program disabled", 0, SCE_GXM_DEPTH_FUNC_ALWAYS, 1, 0, SHAPE_RECT, 0 },
    { "fragment program disabled, no depth or stencil writes", 0, SCE_GXM_DEPTH_FUNC_ALWAYS, 0, 0, SHAPE_RECT, 0 },
    { "depth test never", 1, SCE_GXM_DEPTH_FUNC_NEVER, 1, 0, SHAPE_RECT, 0 },
    { "no depth or stencil writes", 1, SCE_GXM_DEPTH_FUNC_ALWAYS, 0, 0, SHAPE_RECT, 0 },
    { "color masked", 1, SCE_GXM_DEPTH_FUNC_ALWAYS, 1, 1, SHAPE_RECT, 0 },
    { "triangle to x + y = 56", 1, SCE_GXM_DEPTH_FUNC_ALWAYS, 1, 0, SHAPE_TRIANGLE, 56.0f },
    { "triangle to x + y = 62", 1, SCE_GXM_DEPTH_FUNC_ALWAYS, 1, 0, SHAPE_TRIANGLE, 62.0f },
    { "triangle to x + y = 63", 1, SCE_GXM_DEPTH_FUNC_ALWAYS, 1, 0, SHAPE_TRIANGLE, 63.0f },
    { "triangle to x + y = 63.75", 1, SCE_GXM_DEPTH_FUNC_ALWAYS, 1, 0, SHAPE_TRIANGLE, 63.75f },
    { "triangle to x + y = 64", 1, SCE_GXM_DEPTH_FUNC_ALWAYS, 1, 0, SHAPE_TRIANGLE, 64.0f },
    { "triangle to x + y = 64.5", 1, SCE_GXM_DEPTH_FUNC_ALWAYS, 1, 0, SHAPE_TRIANGLE, 64.5f },
    { "rectangle with no pixel centre", 1, SCE_GXM_DEPTH_FUNC_ALWAYS, 1, 0, SHAPE_TINY_RECT, 0 },
};

static unsigned int *color_mem;
static unsigned int *depth_mem;
static SceGxmColorSurface color_surface;
static SceGxmDepthStencilSurface depth_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static SceGxmFragmentProgram *masked_program;

static void fill_words(unsigned int *mem, int count, unsigned int value) {
    volatile unsigned int *words = mem;
    for (int i = 0; i < count; i++)
        words[i] = value;
}

static void setup(void) {
    int error = 0;
    color_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the color memory", error);
    depth_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the depth memory", error);
    if (color_mem == NULL || depth_mem == NULL)
        test_exit();
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("create the color program", error);
    static const SceGxmBlendInfo masked = { SCE_GXM_COLOR_MASK_NONE, FN(NONE), FN(NONE), F(ONE), F(ZERO), F(ONE),
                                            F(ZERO) };
    error = 0;
    masked_program = render_color_program_output(&masked, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("create the masked program", error);
    if (created < 0 || program == NULL || masked_program == NULL)
        test_exit();
}

static int setup_surfaces(void) {
    const int color = sceGxmColorSurfaceInit(&color_surface, SCE_GXM_COLOR_FORMAT_SE5M9M9M9_BGR,
                                             SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                             SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, SIZE, SIZE, SIZE, color_mem);
    if (color < 0)
        return color;
    const int depth = sceGxmDepthStencilSurfaceInit(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                                    SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, depth_mem, NULL);
    if (depth < 0)
        return depth;
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth_surface, 1.0f);
    sceGxmDepthStencilSurfaceSetBackgroundStencil(&depth_surface, 0);
    sceGxmDepthStencilSurfaceSetForceLoadMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    return 0;
}

static void set_depth_stencil(const store_case *c) {
    const SceGxmDepthWriteMode write = c->writes ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED;
    const SceGxmStencilOp pass = c->writes ? SCE_GXM_STENCIL_OP_REPLACE : SCE_GXM_STENCIL_OP_KEEP;
    sceGxmSetFrontDepthFunc(render_context, c->depth_func);
    sceGxmSetBackDepthFunc(render_context, c->depth_func);
    sceGxmSetFrontDepthWriteEnable(render_context, write);
    sceGxmSetBackDepthWriteEnable(render_context, write);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                              SCE_GXM_STENCIL_OP_KEEP, pass, 0xFF, 0xFF);
    sceGxmSetBackStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                             SCE_GXM_STENCIL_OP_KEEP, pass, 0xFF, 0xFF);
    sceGxmSetFrontStencilRef(render_context, STENCIL_REF);
    sceGxmSetBackStencilRef(render_context, STENCIL_REF);
}

// Prints the changed words of each tile of a surface and their bounds
static void report_tiles(const char *name, const char *what, const unsigned int *mem, unsigned int fill) {
    const volatile unsigned int *words = mem;
    for (int t = 0; t < TILES; t++) {
        const unsigned int tx = (t % 2) * TILE, ty = (t / 2) * TILE;
        int changed = 0;
        unsigned int min_x = SIZE, min_y = SIZE, max_x = 0, max_y = 0;
        for (unsigned int y = ty; y < ty + TILE; y++) {
            for (unsigned int x = tx; x < tx + TILE; x++) {
                if (words[y * SIZE + x] == fill)
                    continue;
                changed++;
                min_x = x < min_x ? x : min_x;
                min_y = y < min_y ? y : min_y;
                max_x = x > max_x ? x : max_x;
                max_y = y > max_y ? y : max_y;
            }
        }
        PRINTF(changed, "%s: %s tile (%d, %d) changed words", name, what, t % 2, t / 2);
        if (changed) {
            char line[160];
            const int len = sceClibSnprintf(line, sizeof(line), "%s: %s tile (%d, %d) changed from (%u, %u) to (%u, %u)\n",
                                            name, what, t % 2, t / 2, min_x, min_y, max_x, max_y);
            test_output(line, len < (int)sizeof(line) ? len : (int)sizeof(line) - 1);
        }
    }
}

static void report_depth_values(const char *name) {
    const volatile unsigned int *words = depth_mem;
    unsigned int values[MAX_VALUES];
    int counts[MAX_VALUES];
    int distinct = 0, past = 0;
    for (int i = 0; i < PIXELS; i++) {
        const unsigned int word = words[i];
        if (word == DEPTH_FILL_WORD)
            continue;
        int v = 0;
        while (v < distinct && values[v] != word)
            v++;
        if (v < distinct) {
            counts[v]++;
        } else if (distinct < MAX_VALUES) {
            values[distinct] = word;
            counts[distinct] = 1;
            distinct++;
        }
    }
    for (int i = PIXELS; i < BLOCK_WORDS; i++)
        past += words[i] != DEPTH_FILL_WORD;
    for (int v = 0; v < distinct; v++) {
        PRINTF(values[v], "%s: depth value %d", name, v + 1);
        PRINTF(counts[v], "%s: words with depth value %d", name, v + 1);
    }
    PRINTF(past, "%s: changed depth words past the surface", name);
}

static void run_case(const store_case *c) {
    fill_words(color_mem, BLOCK_WORDS, COLOR_FILL_WORD);
    fill_words(depth_mem, BLOCK_WORDS, DEPTH_FILL_WORD);
    const int init = setup_surfaces();
    PRINTF(init, "%s: set up the surfaces", c->name);
    if (init < 0)
        return;
    const int begin = render_begin_surface(target, NULL, &color_surface, &depth_surface, SIZE, SIZE);
    if (begin >= 0) {
        set_depth_stencil(c);
        if (!c->program_enabled) {
            sceGxmSetFrontFragmentProgramEnable(render_context, SCE_GXM_FRAGMENT_PROGRAM_DISABLED);
            sceGxmSetBackFragmentProgramEnable(render_context, SCE_GXM_FRAGMENT_PROGRAM_DISABLED);
        }
        SceGxmFragmentProgram *const p = c->masked ? masked_program : program;
        if (c->shape == SHAPE_TRIANGLE) {
            const render_color_vertex triangle[3] = { { 4, 4, 0.25f, GREEN }, { c->sum - 4, 4, 0.25f, GREEN },
                                                      { 4, c->sum - 4, 0.25f, GREEN } };
            render_colored(p, SCE_GXM_PRIMITIVE_TRIANGLES, triangle, 3);
        } else if (c->shape == SHAPE_TINY_RECT) {
            render_rect(p, 4.6f, 4.6f, 4.9f, 4.9f, 0.25f, GREEN);
        } else {
            render_rect(p, 4, 4, 20, 20, 0.25f, GREEN);
        }
        if (!c->program_enabled) {
            sceGxmSetFrontFragmentProgramEnable(render_context, SCE_GXM_FRAGMENT_PROGRAM_ENABLED);
            sceGxmSetBackFragmentProgramEnable(render_context, SCE_GXM_FRAGMENT_PROGRAM_ENABLED);
        }
    }
    const int result = render_end_surface();
    PRINTF(begin, "%s: begin scene", c->name);
    PRINTF(result, "%s: render", c->name);
    if (begin < 0)
        return;
    report_tiles(c->name, "color", color_mem, COLOR_FILL_WORD);
    report_tiles(c->name, "depth", depth_mem, DEPTH_FILL_WORD);
    report_depth_values(c->name);
}

int main(void) {
    const int init = render_init();
    PRINT("set up rendering", init);
    if (init < 0)
        test_exit();
    setup();
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        run_case(&cases[i]);
    test_exit();
    return 0;
}
