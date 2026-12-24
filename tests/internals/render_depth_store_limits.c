// Checks whether the color surface clip and the valid region limit what a depth force store writes,
// like they limit the tiles of the color surface a scene rewrites. The color surface is a linear
// A8B8G8R8 surface of 64 by 64 pixels with a stride of 64, and the depth stencil surface a linear
// S8D24 surface of 64 by 64 samples with a stride of 64 and no stencil data, so the stencil sits in
// the top byte of each depth word. Each is at the base of its own 64 KiB USER_RW_UNCACHE block. The
// depth stencil surface has force load disabled, force store enabled, a background depth of 1 and a
// background stencil of 0. The render target is 64 by 64.
//
// Each case fills both blocks with 0x5A5A5A5A, sets the color surface clip, then runs one scene with
// no clear that draws one rectangle at depth 0.25 with the depth test ALWAYS, depth writes on, and a
// stencil test that always passes and replaces the stencil with 0x42. The cases, as clip (inclusive),
// valid region and rectangle:
// - "no clip": the full clip, no valid region, the rectangle from (4, 4) to (60, 60)
// - "clip (8, 8) to (39, 39)": that clip, no valid region, the same rectangle
// - "valid region to (39, 39)": the full clip, a valid region with xMax and yMax 39, the same rectangle
// - "valid region to (31, 31)": the same with xMax and yMax 31
// - "clip (0, 0) to (15, 15), rect in tile (1, 1)": that clip, no valid region, the rectangle from
//   (36, 36) to (44, 44), all outside the clip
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
#define FILL_WORD 0x5A5A5A5Au
#define GREEN 0xFF00FF00u
#define STENCIL_REF 0x42
#define TILE 32
#define TILES 4
#define MAX_VALUES 3

typedef struct limit_case {
    const char *name;
    unsigned int clip[4];
    // 0 for no valid region, or its xMax and yMax
    unsigned int region_max;
    float rect[4];
} limit_case;

static const limit_case cases[] = {
    { "no clip", { 0, 0, SIZE - 1, SIZE - 1 }, 0, { 4, 4, 60, 60 } },
    { "clip (8, 8) to (39, 39)", { 8, 8, 39, 39 }, 0, { 4, 4, 60, 60 } },
    { "valid region to (39, 39)", { 0, 0, SIZE - 1, SIZE - 1 }, 39, { 4, 4, 60, 60 } },
    { "valid region to (31, 31)", { 0, 0, SIZE - 1, SIZE - 1 }, 31, { 4, 4, 60, 60 } },
    { "clip (0, 0) to (15, 15), rect in tile (1, 1)", { 0, 0, 15, 15 }, 0, { 36, 36, 44, 44 } },
};

static unsigned int *color_mem;
static unsigned int *depth_mem;
static SceGxmColorSurface color_surface;
static SceGxmDepthStencilSurface depth_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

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
    program = render_color_program(NULL);
    PRINT("create the color program", program == NULL ? -1 : 0);
    if (created < 0 || program == NULL)
        test_exit();
}

static int setup_surfaces(const limit_case *c) {
    const int color = sceGxmColorSurfaceInit(&color_surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                                             SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                             SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE, color_mem);
    if (color < 0)
        return color;
    sceGxmColorSurfaceSetClip(&color_surface, c->clip[0], c->clip[1], c->clip[2], c->clip[3]);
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

static void depth_writes_on(void) {
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                              SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    sceGxmSetBackStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                             SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    sceGxmSetFrontStencilRef(render_context, STENCIL_REF);
    sceGxmSetBackStencilRef(render_context, STENCIL_REF);
}

// Prints the changed words of each tile of a surface and their bounds
static void report_tiles(const char *name, const char *what, const unsigned int *mem) {
    const volatile unsigned int *words = mem;
    for (int t = 0; t < TILES; t++) {
        const unsigned int tx = (t % 2) * TILE, ty = (t / 2) * TILE;
        int changed = 0;
        unsigned int min_x = SIZE, min_y = SIZE, max_x = 0, max_y = 0;
        for (unsigned int y = ty; y < ty + TILE; y++) {
            for (unsigned int x = tx; x < tx + TILE; x++) {
                if (words[y * SIZE + x] == FILL_WORD)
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
            char line[128];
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
        if (word == FILL_WORD)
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
        past += words[i] != FILL_WORD;
    for (int v = 0; v < distinct; v++) {
        PRINTF(values[v], "%s: depth value %d", name, v + 1);
        PRINTF(counts[v], "%s: words with depth value %d", name, v + 1);
    }
    PRINTF(past, "%s: changed depth words past the surface", name);
}

static void run_case(const limit_case *c) {
    fill_words(color_mem, BLOCK_WORDS, FILL_WORD);
    fill_words(depth_mem, BLOCK_WORDS, FILL_WORD);
    const int init = setup_surfaces(c);
    PRINTF(init, "%s: set up the surfaces", c->name);
    if (init < 0)
        return;
    const SceGxmValidRegion region = { c->region_max, c->region_max };
    const int begin = render_begin_surface(target, c->region_max ? &region : NULL, &color_surface, &depth_surface,
                                           SIZE, SIZE);
    if (begin >= 0) {
        depth_writes_on();
        render_rect(program, c->rect[0], c->rect[1], c->rect[2], c->rect[3], 0.25f, GREEN);
    }
    const int result = render_end_surface();
    PRINTF(begin, "%s: begin scene", c->name);
    PRINTF(result, "%s: render", c->name);
    if (begin < 0)
        return;
    report_tiles(c->name, "color", color_mem);
    report_tiles(c->name, "depth", depth_mem);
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
