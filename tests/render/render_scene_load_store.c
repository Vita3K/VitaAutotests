// Checks which depth stencil surface sceGxmBeginSceneEx loads depth and stencil from and stores them to,
// which background a scene starts from without a force load, and which surface's force load and force
// store modes count, when it gets separate load and store surfaces. It also checks whether
// sceGxmBeginSceneEx takes a load surface without a store surface, or a store surface without a load
// surface.
//
// The color surface is A8B8G8R8, linear, 64 by 64 pixels with a stride of 64, at the base of a 64 KiB
// USER_RW_UNCACHE block, with a render target of 64 by 64. The depth stencil surfaces A and B are S8D24
// and linear, 64 by 64 samples with a stride of 64, each at the base of its own 64 KiB USER_RW_UNCACHE
// block, with no stencil data, so the stencil sits in the top byte of each word. Sample (x, y) is word
// y * 64 + x of its block.
// A has a background depth of 1 and a background stencil of 0. B has a background depth of 0.875 and a
// background stencil of 0x33. A scene without a force load starts from the background of its load
// surface, so the backgrounds differ to show which one it started from.
//
// Before each case every word of the color block holds gray 0xFF808080, and every word of the B block
// holds 0x5A5A5A5A. A holds 0x10400000 in rows 0 to 15, which is depth 0.25 with stencil 0x10, and
// 0x10C00000 in rows 16 to 63, which is depth 0.75 with stencil 0x10, and 0x5A5A5A5A past the surface.
// Then the case sets the force load and force store modes of A and B, and runs one scene, which draws a
// green 0xFF00FF00 rectangle from (4, 4) to (28, 28) at depth 0.5, with the depth test LESS, depth writes
// on, and a stencil test that always passes and keeps the stencil. The depth test passes where the depth
// it tests against is above 0.5, so the rectangle fails over depth 0.25 and passes over depth 0.75 and
// over the backgrounds of 1 and 0.875. "load on" and "store on" below mean the force load and force
// store modes enabled. The cases:
// - "load A store B": sceGxmBeginSceneEx with A to load and B to store, both with load on and store on
// - "load none store B": the same with no load surface
// - "load A store none": the same with no store surface
// - "load A store A": the same with A to load and to store
// - "begin scene with A": sceGxmBeginScene with A, for comparison with the case before
// - "load A store B, no force loads": A to load and B to store, both with load off and store on
// - "load A store B, load on A only": the same with load on for A and load off for B
// - "load A store B, load on B only": the same with load off for A and load on for B
// - "load A store B, store on B only": A to load and B to store, both with load on, and store on for B only
// - "load none store none": sceGxmBeginSceneEx with no load and no store surface, all modes on
//
// The test first prints the result of each setup call, and stops when one fails. Each case prints its
// begin scene result. If the scene began, the case draws and prints the render result, the first error
// of the draw or the scene end, and if that is an error, nothing more is reported for the case. Then,
// after sceGxmFinish, each case reports:
// - the green pixels under the rectangle, and the pixels outside it that hold something other than gray
// - for A and then B, the first 4 distinct values among the 24 by 24 samples under the rectangle, in
//   order of first appearance, each with how many of those samples hold it
// The B report is left out for "load A store none". A scene that fails to begin draws nothing, so its
// reports show what the case wrote to the memory.
// Last it prints the result of destroying the render target.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define PIXELS (SIZE * SIZE)
#define BLOCK_SIZE (64 * 1024)
#define BLOCK_WORDS (BLOCK_SIZE / 4)
#define GRAY 0xFF808080u
#define GREEN 0xFF00FF00u
#define B_FILL 0x5A5A5A5Au
#define MAX_VALUES 4
// The green rectangle covers the samples from RECT_FROM up to RECT_TO on both axes
#define RECT_FROM 4
#define RECT_TO 28

// vitasdk has a stub for it but no prototype
int sceGxmBeginSceneEx(SceGxmContext *context, unsigned int flags, const SceGxmRenderTarget *renderTarget,
                       const SceGxmValidRegion *validRegion, SceGxmSyncObject *vertexSyncObject,
                       SceGxmSyncObject *fragmentSyncObject, const SceGxmColorSurface *colorSurface,
                       const SceGxmDepthStencilSurface *loadDepthStencil,
                       const SceGxmDepthStencilSurface *storeDepthStencil);

enum surface_choice { NONE, SURFACE_A, SURFACE_B };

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
    { "load A store B, store on B only", 0, SURFACE_A, SURFACE_B, 1, 0, 1, 1 },
    { "load none store none", 0, NONE, NONE, 1, 1, 1, 1 },
};

static volatile unsigned int *color_mem, *a_mem, *b_mem;
static SceGxmColorSurface color_surface;
static SceGxmDepthStencilSurface a_surface, b_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

// Maps pixels of the 64 by 64 surface to clip space, like render_begin_surface() does
static const float surface_wvp[16] = {
    2.0f / SIZE, 0, 0, 0, 0, -2.0f / SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
};

// The word that word i of A holds before each case: depth 0.25 with stencil 0x10 in the first 16 rows,
// and depth 0.75 with stencil 0x10 in the rest
static unsigned int a_word(int i) {
    return i < PIXELS / 4 ? 0x10400000u : 0x10C00000u;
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
    return NULL;
}

static void set_modes(SceGxmDepthStencilSurface *surface, int load, int store) {
    sceGxmDepthStencilSurfaceSetForceLoadMode(surface, load ? SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED
                                                            : SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(surface, store ? SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED
                                                              : SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
}

// Sets the state render_begin() sets for the 64 by 64 surface, then the depth test LESS with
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

// Whether sample (x, y) is under the green rectangle
static int under_rect(int x, int y) {
    return x >= RECT_FROM && x < RECT_TO && y >= RECT_FROM && y < RECT_TO;
}

// Reports the green pixels under the rectangle, and the pixels outside it that are not gray
static void report_color(const char *name) {
    int green = 0, changed = 0;
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            const unsigned int value = color_mem[y * SIZE + x];
            if (under_rect(x, y))
                green += value == GREEN;
            else
                changed += value != GRAY;
        }
    }
    PRINTF(green, "%s: green pixels under the rectangle", name);
    PRINTF(changed, "%s: pixels outside the rectangle that changed", name);
}

// Reports the first MAX_VALUES distinct words under the rectangle of a depth surface block, in order
// of first appearance, each with how many of its samples hold it
static void report_depth(const char *name, const char *what, volatile unsigned int *mem) {
    unsigned int values[MAX_VALUES];
    int counts[MAX_VALUES];
    int distinct = 0;
    for (int y = RECT_FROM; y < RECT_TO; y++) {
        for (int x = RECT_FROM; x < RECT_TO; x++) {
            const unsigned int value = mem[y * SIZE + x];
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
    }
    for (int v = 0; v < distinct; v++) {
        PRINTF(values[v], "%s: %s value %d", name, what, v + 1);
        PRINTF(counts[v], "%s: %s words with value %d", name, what, v + 1);
    }
}

static void run_case(const struct scene_case *c) {
    fill();
    set_modes(&a_surface, c->a_load, c->a_store);
    set_modes(&b_surface, c->b_load, c->b_store);
    const SceGxmDepthStencilSurface *load = surface_of(c->load);
    const SceGxmDepthStencilSurface *store = surface_of(c->store);
    int begin;
    if (c->begin_scene)
        begin = sceGxmBeginScene(render_context, 0, target, NULL, NULL, NULL, &color_surface, load);
    else
        begin = sceGxmBeginSceneEx(render_context, 0, target, NULL, NULL, NULL, &color_surface, load, store);
    PRINTF(begin, "%s: begin scene", c->name);
    // A scene that fails to begin draws nothing, so the memory still holds what the case wrote to it
    if (begin >= 0) {
        set_state();
        render_rect(program, RECT_FROM, RECT_FROM, RECT_TO, RECT_TO, 0.5f, GREEN);
        const int render = render_end_surface();
        PRINTF(render, "%s: render", c->name);
        // Nothing is reported after a draw that failed, since its result is not defined
        if (render < 0)
            return;
    }
    report_color(c->name);
    report_depth(c->name, "A", a_mem);
    // A case with a load surface and no store surface reports only A
    if (c->load == NONE || c->store != NONE)
        report_depth(c->name, "B", b_mem);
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
    if (setup_depth("A", &a_surface, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, a_mem, 1.0f, 0) < 0 ||
        setup_depth("B", &b_surface, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, b_mem, 0.875f, 0x33) < 0)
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
