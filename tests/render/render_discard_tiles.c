// Checks which tiles a scene writes for draws with a fragment program that discards every fragment,
// on a color surface and, with force store, a depth stencil surface. The color surface is a linear
// SE5M9M9M9_BGR surface of 64 by 64 pixels with a stride of 64, a 64 bit output register and HALF4
// output. Its block is filled with 0x80040201, a value the reload of a written back tile turns into
// 0x44020100, so every word of a written back tile changes. The depth stencil surface is a linear
// S8D24 surface of 64 by 64 samples with a stride of 64 and no stencil data, so the stencil sits in
// the top byte of each depth word, its block filled with 0x5A5A5A5A. Each is at the base of its own
// 64 KiB USER_RW_UNCACHE block. The depth stencil surface has force load disabled, force store
// enabled, a background depth of 1 and a background stencil of 0. The render target is 64 by 64, the
// color surface clip the whole surface.
//
// The discarding program is discard_f, see common/shaders/README.md. Each case fills both blocks,
// then runs one scene with no clear that draws one green shape at depth 0.25, with depth writes on
// and the stencil test always passing with REPLACE of 0x42. The cases, as program, depth function
// and shape:
// - "control": the color program, ALWAYS, the rectangle from (4, 4) to (20, 20), inside tile (0, 0)
// - "discard": the discarding program, ALWAYS, the same rectangle
// - "discard, depth test never": the discarding program, NEVER, the same rectangle
// - "triangle to x + y = 64.5" and "discard, triangle to x + y = 64.5": the color program, then the
//   discarding program, ALWAYS, the triangle (4, 4), (60.5, 4), (4, 60.5), which reaches tile (1, 1)
//   only at its corner (32, 32) and the edge next to it, with no pixel centre there
// - "discard, then control in tile (1, 1)": the discarding program with the rectangle, then the
//   color program with the rectangle from (36, 36) to (52, 52), inside tile (1, 1), in one scene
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

enum shape { SHAPE_RECT, SHAPE_TRIANGLE, SHAPE_RECT_THEN_CONTROL };

typedef struct discard_case {
    const char *name;
    int discard;
    SceGxmDepthFunc depth_func;
    enum shape shape;
} discard_case;

static const discard_case cases[] = {
    { "control", 0, SCE_GXM_DEPTH_FUNC_ALWAYS, SHAPE_RECT },
    { "discard", 1, SCE_GXM_DEPTH_FUNC_ALWAYS, SHAPE_RECT },
    { "discard, depth test never", 1, SCE_GXM_DEPTH_FUNC_NEVER, SHAPE_RECT },
    { "triangle to x + y = 64.5", 0, SCE_GXM_DEPTH_FUNC_ALWAYS, SHAPE_TRIANGLE },
    { "discard, triangle to x + y = 64.5", 1, SCE_GXM_DEPTH_FUNC_ALWAYS, SHAPE_TRIANGLE },
    { "discard, then control in tile (1, 1)", 1, SCE_GXM_DEPTH_FUNC_ALWAYS, SHAPE_RECT_THEN_CONTROL },
};

static unsigned int *color_mem;
static unsigned int *depth_mem;
static SceGxmColorSurface color_surface;
static SceGxmDepthStencilSurface depth_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static SceGxmFragmentProgram *discard_program;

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
    error = 0;
    discard_program = render_discard_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("create the discard program", error);
    if (created < 0 || program == NULL || discard_program == NULL)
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

static void set_depth_stencil(const discard_case *c) {
    const SceGxmDepthWriteMode write = SCE_GXM_DEPTH_WRITE_ENABLED;
    const SceGxmStencilOp pass = SCE_GXM_STENCIL_OP_REPLACE;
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

static void run_case(const discard_case *c) {
    fill_words(color_mem, BLOCK_WORDS, COLOR_FILL_WORD);
    fill_words(depth_mem, BLOCK_WORDS, DEPTH_FILL_WORD);
    const int init = setup_surfaces();
    PRINTF(init, "%s: set up the surfaces", c->name);
    if (init < 0)
        return;
    const int begin = render_begin_surface(target, NULL, &color_surface, &depth_surface, SIZE, SIZE);
    if (begin >= 0) {
        set_depth_stencil(c);
        SceGxmFragmentProgram *const p = c->discard ? discard_program : program;
        if (c->shape == SHAPE_TRIANGLE) {
            const render_color_vertex triangle[3] = { { 4, 4, 0.25f, GREEN }, { 60.5f, 4, 0.25f, GREEN },
                                                      { 4, 60.5f, 0.25f, GREEN } };
            render_colored(p, SCE_GXM_PRIMITIVE_TRIANGLES, triangle, 3);
        } else {
            render_rect(p, 4, 4, 20, 20, 0.25f, GREEN);
        }
        if (c->shape == SHAPE_RECT_THEN_CONTROL)
            render_rect(program, 36, 36, 52, 52, 0.25f, GREEN);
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
