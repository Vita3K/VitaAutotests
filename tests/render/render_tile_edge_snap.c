// Checks how close a triangle edge must come to a tile before the scene writes that tile, to find
// the grid the vertex positions snap to before the tile decision. The color surface is linear
// A8B8G8R8 of 64 by 64 pixels with a stride of 64 and a 32 bit output register, its block filled with
// 0xFF808080, so its changed words are the drawn pixels. The depth stencil surface is a linear S8D24
// surface of 64 by 64 samples with force load disabled, force store enabled and a background depth
// of 1, its block filled with 0x5A5A5A5A, so every depth word of a tile the scene writes changes, as
// in render_touched_tile_rules. Each is at the base of its own 64 KiB USER_RW_UNCACHE block. The
// render target is 64 by 64.
//
// Each case fills both blocks and runs one scene with no clear that draws one green triangle at
// depth 0.25, depth test always, depth writes on. Positions are in pixels of the target.
// - "towards tile (1, 1), x + y = s": the triangle (4, 4), (s - 4, 4), (4, s - 4). Its long edge is
//   the line x + y = s, the triangle is the side below it. It reaches the closed square of tile
//   (1, 1) only at the corner (32, 32), when the snapped edge has a sum of 64 or more. It holds
//   pixel centres in tile (0, 0).
// - "towards tile (0, 0), x + y = t": the triangle (60, 60), (60, t - 60), (t - 60, 60), the side
//   above the line x + y = t. It reaches the closed square of tile (0, 0) only at the corner
//   (32, 32), when the snapped edge has a sum of 64 or less. It holds pixel centres in tile (1, 1).
// The values sit on either side of the thresholds of snapping to 1/16, 1/256 and 1/4096 of a pixel,
// rounded to nearest or down. Rounding down moves the first edge away from tile (1, 1) and the second
// one towards tile (0, 0), so the two families tell rounding to nearest from rounding down.
//
// Each case prints its begin scene and render results, then for the color surface and the depth
// stencil surface, each split into 4 tiles of 32 by 32 pixels from (32 x, 32 y), the number of
// changed words of each tile. A written tile shows as 1024 changed depth words.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define BLOCK_SIZE (64 * 1024)
#define BLOCK_WORDS (BLOCK_SIZE / 4)
#define COLOR_FILL_WORD 0xFF808080u
#define DEPTH_FILL_WORD 0x5A5A5A5Au
#define GREEN 0xFF00FF00u
#define TILE 32
#define TILES 4

typedef struct snap_case {
    const char *name;
    // 0: the triangle below x + y = sum, towards tile (1, 1). 1: above it, towards tile (0, 0).
    int above;
    float sum;
} snap_case;

static const snap_case cases[] = {
    { "towards tile (1, 1), x + y = 63.95", 0, 63.95f },
    { "towards tile (1, 1), x + y = 63.96", 0, 63.96f },
    { "towards tile (1, 1), x + y = 63.965", 0, 63.965f },
    { "towards tile (1, 1), x + y = 63.97", 0, 63.97f },
    { "towards tile (1, 1), x + y = 63.975", 0, 63.975f },
    { "towards tile (1, 1), x + y = 63.98", 0, 63.98f },
    { "towards tile (1, 1), x + y = 63.99", 0, 63.99f },
    { "towards tile (1, 1), x + y = 63.995", 0, 63.995f },
    { "towards tile (1, 1), x + y = 63.997", 0, 63.997f },
    { "towards tile (1, 1), x + y = 63.998", 0, 63.998f },
    { "towards tile (1, 1), x + y = 63.9982", 0, 63.9982f },
    { "towards tile (1, 1), x + y = 63.999", 0, 63.999f },
    { "towards tile (1, 1), x + y = 63.9998", 0, 63.9998f },
    { "towards tile (1, 1), x + y = 63.9999", 0, 63.9999f },
    { "towards tile (1, 1), x + y = 64", 0, 64.0f },
    { "towards tile (0, 0), x + y = 64", 1, 64.0f },
    { "towards tile (0, 0), x + y = 64.0001", 1, 64.0001f },
    { "towards tile (0, 0), x + y = 64.0002", 1, 64.0002f },
    { "towards tile (0, 0), x + y = 64.001", 1, 64.001f },
    { "towards tile (0, 0), x + y = 64.0019", 1, 64.0019f },
    { "towards tile (0, 0), x + y = 64.0021", 1, 64.0021f },
    { "towards tile (0, 0), x + y = 64.003", 1, 64.003f },
    { "towards tile (0, 0), x + y = 64.0038", 1, 64.0038f },
    { "towards tile (0, 0), x + y = 64.004", 1, 64.004f },
    { "towards tile (0, 0), x + y = 64.01", 1, 64.01f },
    { "towards tile (0, 0), x + y = 64.03", 1, 64.03f },
    { "towards tile (0, 0), x + y = 64.032", 1, 64.032f },
    { "towards tile (0, 0), x + y = 64.05", 1, 64.05f },
    { "towards tile (0, 0), x + y = 64.06", 1, 64.06f },
    { "towards tile (0, 0), x + y = 64.065", 1, 64.065f },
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
    if (created < 0 || program == NULL)
        test_exit();
}

static int setup_surfaces(void) {
    const int color = sceGxmColorSurfaceInit(&color_surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                                             SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                             SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE, color_mem);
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

// Prints the changed words of each tile of a surface
static void report_tiles(const char *name, const char *what, const unsigned int *mem, unsigned int fill) {
    const volatile unsigned int *words = mem;
    for (int t = 0; t < TILES; t++) {
        const unsigned int tx = (t % 2) * TILE, ty = (t / 2) * TILE;
        int changed = 0;
        for (unsigned int y = ty; y < ty + TILE; y++) {
            for (unsigned int x = tx; x < tx + TILE; x++)
                changed += words[y * SIZE + x] != fill;
        }
        PRINTF(changed, "%s: %s tile (%d, %d) changed words", name, what, t % 2, t / 2);
    }
}

static void run_case(const snap_case *c) {
    fill_words(color_mem, BLOCK_WORDS, COLOR_FILL_WORD);
    fill_words(depth_mem, BLOCK_WORDS, DEPTH_FILL_WORD);
    const int init = setup_surfaces();
    PRINTF(init, "%s: set up the surfaces", c->name);
    if (init < 0)
        return;
    const int begin = render_begin_surface(target, NULL, &color_surface, &depth_surface, SIZE, SIZE);
    if (begin >= 0) {
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        if (c->above) {
            const render_color_vertex triangle[3] = { { 60, 60, 0.25f, GREEN }, { 60, c->sum - 60, 0.25f, GREEN },
                                                      { c->sum - 60, 60, 0.25f, GREEN } };
            render_colored(program, SCE_GXM_PRIMITIVE_TRIANGLES, triangle, 3);
        } else {
            const render_color_vertex triangle[3] = { { 4, 4, 0.25f, GREEN }, { c->sum - 4, 4, 0.25f, GREEN },
                                                      { 4, c->sum - 4, 0.25f, GREEN } };
            render_colored(program, SCE_GXM_PRIMITIVE_TRIANGLES, triangle, 3);
        }
    }
    const int result = render_end_surface();
    PRINTF(begin, "%s: begin scene", c->name);
    PRINTF(result, "%s: render", c->name);
    if (begin < 0)
        return;
    report_tiles(c->name, "color", color_mem, COLOR_FILL_WORD);
    report_tiles(c->name, "depth", depth_mem, DEPTH_FILL_WORD);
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
