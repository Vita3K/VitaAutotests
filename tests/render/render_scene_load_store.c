// Checks which depth stencil surface sceGxmBeginSceneEx loads depth and stencil from, which it stores
// them to, whose background depth and stencil a scene starts from without a force load, and which
// surface's force load and force store modes count, when it gets separate load and store surfaces.
// sceGxmBeginSceneEx takes one color surface, so only depth and stencil have a load and a store
// surface. It also checks whether sceGxmBeginSceneEx takes one of the two surfaces without the other,
// or neither, and whether a tiled load surface can store to a linear store surface.
//
// The color surface is A8B8G8R8, linear, 64 by 64 pixels with a stride of 64, at the base of a 64 KiB
// USER_RW_UNCACHE block, with a render target of 64 by 64. The two depth stencil surfaces, A and B,
// are S8D24, tiled, 64 by 64 samples with a stride of 64, each with its depth data at the base of a
// 64 KiB USER_RW_UNCACHE block and no stencil data, so the stencil sits in the top byte of each word.
// A third surface, linear B, is the same as B but linear, over the same block as B.
// A has a background depth of 1 and a background stencil of 0. B and linear B have a background depth
// of 0.875 and a background stencil of 0x33. The backgrounds differ so that the stored words show whose
// background a scene starts from, since the draw passes on both. A tile is 32 by 32 pixels of the
// color surface, and 1024 words of a tiled depth surface: tile (x, y) is the 1024 words from
// (2 y + x) times 1024. The B block is reported in the same groups of 1024 words for linear B too,
// where a group of 1024 words is 16 rows of 64 samples.
//
// Before each case every word of the color block holds gray 0xFF808080, every word of the B block
// holds 0x5A5A5A5A, and the A block holds 0x5A5A5A5A past the surface and, in the surface:
// - in tile (0, 0), 0x10400000, which is stencil 0x10 and depth 0.25, in its first 512 words, and
//   0x10C00000, depth 0.75, in the other 512
// - in tiles (1, 0), (0, 1) and (1, 1), depth 0.25 with the stencils 0x11, 0x12 and 0x13
// Then the case sets the force load and force store mode of A, B and linear B, the last two the same,
// and runs one scene, which draws a green 0xFF00FF00 rectangle from (4, 4) to (28, 28) at depth 0.5,
// inside tile (0, 0), with the depth test LESS, depth writes on, and a stencil test that always passes
// and keeps the stencil. It passes where the depth it tests against is above 0.5, so it fails on a
// depth of 0.25 and on the 0x5A5A5A5A words, which read as a depth of about 0.35. "load on" and
// "store on" below mean the force load and force store modes enabled. The cases:
// - "load A store B": sceGxmBeginSceneEx with A to load and B to store, both with load on and store on
// - "load none store B": the same with no load surface, to see whether sceGxmBeginSceneEx takes a
//   store surface alone
// - "load A store none": the same with no store surface, to see whether it takes a load surface alone
// - "load A store A": the same with A to load and to store
// - "begin scene with A": sceGxmBeginScene with A, for comparison with the case before
// - "load A store B, no force loads": A to load and B to store, both with load off and store on
// - "load A store B, load on A only": the same with load on on A and load off on B
// - "load A store B, load on B only": the same with load off on A and load on on B
// - "load A store B, store on A only": A to load and B to store, both with load on, store on on A and
//   store off on B
// - "load A store B, store on B only": the same with store off on A and store on on B
// - "load none store B, all modes off": "load none store B" with load off and store off on A and B
// - "load A store none, all modes off": "load A store none" with load off and store off on A and B
// - "load none store none": sceGxmBeginSceneEx with no load and no store surface, all modes on
// - "load A store linear B": A to load and linear B to store, both with load on and store on
//
// The test first prints the result of each setup call, and stops when one fails. Each case prints its
// begin scene result, and when the scene began, the render result, which is the first error of the
// draw or the scene end, then reports, all read after sceGxmFinish:
// - the green pixels of each color tile, then the pixels that hold neither gray nor green, and the
//   index and value of the first of them when there are any
// - for A and then B, the changed words of each tile, a word being changed when it no longer holds
//   what the case wrote to it, then the first 4 distinct changed values in order of first appearance
//   with how many words hold each, then the changed words past the surface, only when there are any
// Last it prints the result of destroying the render target.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define PIXELS (SIZE * SIZE)
#define BLOCK_SIZE (64 * 1024)
#define BLOCK_WORDS (BLOCK_SIZE / 4)
#define TILE 32
#define TILE_WORDS (TILE * TILE)
#define TILES_X (SIZE / TILE)
#define TILES (PIXELS / TILE_WORDS)
#define GRAY 0xFF808080u
#define GREEN 0xFF00FF00u
#define B_FILL 0x5A5A5A5Au
#define MAX_VALUES 4

// vitasdk has a stub for it but no prototype
int sceGxmBeginSceneEx(SceGxmContext *context, unsigned int flags, const SceGxmRenderTarget *renderTarget,
                       const SceGxmValidRegion *validRegion, SceGxmSyncObject *vertexSyncObject,
                       SceGxmSyncObject *fragmentSyncObject, const SceGxmColorSurface *colorSurface,
                       const SceGxmDepthStencilSurface *loadDepthStencil,
                       const SceGxmDepthStencilSurface *storeDepthStencil);

enum surface_choice { NONE, SURFACE_A, SURFACE_B, SURFACE_B_LINEAR };

static const struct scene_case {
    const char *name;
    // Whether the scene begins with sceGxmBeginScene on the load surface instead
    int begin_scene;
    enum surface_choice load, store;
    int a_load, a_store, b_load, b_store;
} cases[] = {
    { "load A store B", 0, SURFACE_A, SURFACE_B, 1, 1, 1, 1 },
    { "load none store B", 0, NONE, SURFACE_B, 1, 1, 1, 1 },
    { "load A store none", 0, SURFACE_A, NONE, 1, 1, 1, 1 },
    { "load A store A", 0, SURFACE_A, SURFACE_A, 1, 1, 1, 1 },
    { "begin scene with A", 1, SURFACE_A, SURFACE_A, 1, 1, 1, 1 },
    { "load A store B, no force loads", 0, SURFACE_A, SURFACE_B, 0, 1, 0, 1 },
    { "load A store B, load on A only", 0, SURFACE_A, SURFACE_B, 1, 1, 0, 1 },
    { "load A store B, load on B only", 0, SURFACE_A, SURFACE_B, 0, 1, 1, 1 },
    { "load A store B, store on A only", 0, SURFACE_A, SURFACE_B, 1, 1, 1, 0 },
    { "load A store B, store on B only", 0, SURFACE_A, SURFACE_B, 1, 0, 1, 1 },
    { "load none store B, all modes off", 0, NONE, SURFACE_B, 0, 0, 0, 0 },
    { "load A store none, all modes off", 0, SURFACE_A, NONE, 0, 0, 0, 0 },
    { "load none store none", 0, NONE, NONE, 1, 1, 1, 1 },
    { "load A store linear B", 0, SURFACE_A, SURFACE_B_LINEAR, 1, 1, 1, 1 },
};

static volatile unsigned int *color_mem, *a_mem, *b_mem;
static SceGxmColorSurface color_surface;
static SceGxmDepthStencilSurface a_surface, b_surface, b_linear_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

// Maps pixels of the 64 by 64 surface to clip space, like render_begin_surface() does
static const float surface_wvp[16] = {
    2.0f / SIZE, 0, 0, 0, 0, -2.0f / SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
};

// The word that word i of A holds before each case
static unsigned int a_word(int i) {
    const int tile = i / TILE_WORDS;
    if (tile == 0)
        return i < TILE_WORDS / 2 ? 0x10400000u : 0x10C00000u;
    return ((0x10u + tile) << 24) | 0x00400000u;
}

// Writes the words every case starts from to the three blocks, one volatile store each
static void fill(void) {
    for (int i = 0; i < BLOCK_WORDS; i++) {
        color_mem[i] = GRAY;
        a_mem[i] = i < PIXELS ? a_word(i) : B_FILL;
        b_mem[i] = B_FILL;
    }
}

static const SceGxmDepthStencilSurface *surface_of(enum surface_choice choice) {
    if (choice == SURFACE_A)
        return &a_surface;
    if (choice == SURFACE_B)
        return &b_surface;
    if (choice == SURFACE_B_LINEAR)
        return &b_linear_surface;
    return NULL;
}

static void set_modes(SceGxmDepthStencilSurface *surface, int load, int store) {
    sceGxmDepthStencilSurfaceSetForceLoadMode(surface, load ? SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED
                                                            : SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(surface, store ? SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED
                                                              : SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
}

// Sets the state render_begin_surface() sets for the 64 by 64 surface, then the depth test LESS with
// depth writes on
static void set_state(void) {
    render_draw_into(NULL);
    sceGxmSetViewport(render_context, SIZE / 2.0f, SIZE / 2.0f, SIZE / 2.0f, -(SIZE / 2.0f), 0.0f, 1.0f);
    render_set_transform(surface_wvp);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_LESS);
    sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_LESS);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
}

// The tile of pixel i of the linear color surface
static int color_tile(int i) {
    const int x = i % SIZE, y = i / SIZE;
    return (y / TILE) * TILES_X + x / TILE;
}

static void report_color(const char *name) {
    int green[TILES] = { 0 };
    int other = 0, first = -1;
    for (int i = 0; i < PIXELS; i++) {
        const unsigned int value = color_mem[i];
        if (value == GREEN) {
            green[color_tile(i)]++;
        } else if (value != GRAY) {
            if (first < 0)
                first = i;
            other++;
        }
    }
    for (int t = 0; t < TILES; t++)
        PRINTF(green[t], "%s: green pixels in tile (%d, %d)", name, t % TILES_X, t / TILES_X);
    PRINTF(other, "%s: pixels neither gray nor green", name);
    if (first >= 0) {
        PRINTF(first, "%s: first other pixel index", name);
        PRINTF(color_mem[first], "%s: first other pixel value", name);
    }
}

// Reports the words of a depth surface block that no longer hold what fill() wrote
static void report_depth(const char *name, const char *what, volatile unsigned int *mem, int is_a) {
    int tiles[TILES] = { 0 };
    unsigned int values[MAX_VALUES];
    int counts[MAX_VALUES];
    int distinct = 0, past = 0;
    for (int i = 0; i < BLOCK_WORDS; i++) {
        const unsigned int value = mem[i];
        if (value == (is_a && i < PIXELS ? a_word(i) : B_FILL))
            continue;
        if (i >= PIXELS) {
            past++;
            continue;
        }
        tiles[i / TILE_WORDS]++;
        int v = 0;
        while (v < distinct && values[v] != value)
            v++;
        if (v < distinct) {
            counts[v]++;
        } else if (distinct < MAX_VALUES) {
            values[distinct] = value;
            counts[distinct] = 1;
            distinct++;
        }
    }
    for (int t = 0; t < TILES; t++)
        PRINTF(tiles[t], "%s: %s changed words in tile (%d, %d)", name, what, t % TILES_X, t / TILES_X);
    for (int v = 0; v < distinct; v++) {
        PRINTF(values[v], "%s: %s value %d", name, what, v + 1);
        PRINTF(counts[v], "%s: %s words with value %d", name, what, v + 1);
    }
    if (past > 0)
        PRINTF(past, "%s: %s changed words past the surface", name, what);
}

static void run_case(const struct scene_case *c) {
    fill();
    set_modes(&a_surface, c->a_load, c->a_store);
    set_modes(&b_surface, c->b_load, c->b_store);
    set_modes(&b_linear_surface, c->b_load, c->b_store);
    const SceGxmDepthStencilSurface *load = surface_of(c->load);
    const SceGxmDepthStencilSurface *store = surface_of(c->store);
    int begin;
    if (c->begin_scene)
        begin = sceGxmBeginScene(render_context, 0, target, NULL, NULL, NULL, &color_surface, load);
    else
        begin = sceGxmBeginSceneEx(render_context, 0, target, NULL, NULL, NULL, &color_surface, load, store);
    PRINTF(begin, "%s: begin scene", c->name);
    // A scene that fails to begin is not ended
    if (begin < 0)
        return;
    set_state();
    render_rect(program, 4, 4, 28, 28, 0.5f, GREEN);
    PRINTF(render_end_surface(), "%s: render", c->name);
    report_color(c->name);
    report_depth(c->name, "A", a_mem, 1);
    report_depth(c->name, "B", b_mem, 0);
}

// Makes a depth stencil surface over mem with its background, and prints the init result
static int setup_depth(const char *what, SceGxmDepthStencilSurface *surface, SceGxmDepthStencilSurfaceType type,
                       volatile unsigned int *mem, float depth, unsigned char stencil) {
    const int init =
        sceGxmDepthStencilSurfaceInit(surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, type, SIZE, (void *)mem, NULL);
    PRINTF(init, "set up depth stencil surface %s", what);
    if (init < 0)
        return init;
    sceGxmDepthStencilSurfaceSetBackgroundDepth(surface, depth);
    sceGxmDepthStencilSurfaceSetBackgroundStencil(surface, stencil);
    return 0;
}

// Makes the memory blocks, the surfaces and the render target, and prints each step
static void setup_surfaces(void) {
    int error = 0;
    color_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the color memory", error);
    error = 0;
    a_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the memory of A", error);
    error = 0;
    b_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the memory of B", error);
    if (color_mem == NULL || a_mem == NULL || b_mem == NULL)
        test_exit();
    const int init = sceGxmColorSurfaceInit(&color_surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                            SIZE, SIZE, (void *)color_mem);
    PRINT("set up the color surface", init);
    if (init < 0)
        test_exit();
    if (setup_depth("A", &a_surface, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, a_mem, 1.0f, 0) < 0 ||
        setup_depth("B", &b_surface, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, b_mem, 0.875f, 0x33) < 0 ||
        setup_depth("linear B", &b_linear_surface, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, b_mem, 0.875f, 0x33) < 0)
        test_exit();
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    if (created < 0)
        test_exit();
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    program = render_color_program(NULL);
    PRINT("create the color program", program == NULL ? -1 : 0);
    if (program == NULL)
        test_exit();
    setup_surfaces();
    for (int i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); i++)
        run_case(&cases[i]);
    PRINT("destroy the render target", sceGxmDestroyRenderTarget(target));
    test_exit();
    return 0;
}
