// Checks which CPU writes to a scene's surfaces survive when they land before the scene is done. The
// surfaces are 128 by 128 pixels: a linear A8B8G8R8 color surface with a 32 bit output register, and
// a linear S8D24 depth stencil surface with no stencil data, force store enabled, a background depth
// of 1 and a background stencil of 0. Each is at the base of its own 64 KiB USER_RW_UNCACHE block,
// filled with 0x5A5A5A5A before each case. Tiles are 32 by 32 pixels. The scenes have no clear, the
// depth test always passes and depth writes are on.
//
// The CPU writes 0xA5000000 plus the word's index.
// - "queued": a scene on another surface, with 4092 blended layers over all of it, is still in its
//   fragment work when the tested scene is ended and the CPU writes every word of both surfaces. The
//   tested scene draws a green rectangle from (8, 8) to (56, 56) at depth 0.5, which touches tiles
//   (0, 0) to (1, 1). It runs with the depth force load disabled, then enabled.
// - "running": the tested scene draws the green rectangle from (0, 0) to (32, 32), all of tile (0, 0),
//   and 8184 blended layers over tile (3, 3). The CPU waits until every word of tile (0, 0) changed in
//   both surfaces, then writes every word outside tile (3, 3).
//
// Each case prints the value of the notification that says the work is not done (0) or done (1),
// read before the first and after the last CPU write: of the other scene for "queued", of the
// tested scene for "running". A case that missed its window, since the work was done before the
// last write, runs again, up to 10 times, and only the last run is printed. Then, after
// sceGxmFinish(), it prints for each surface how many words of the untouched and of the touched
// tiles hold the CPU's value, the fill, the green color or the background depth, and anything else.
// "running" leaves tile (3, 3) out of the counts.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 128
#define PIXELS (SIZE * SIZE)
#define TILE 32
#define BLOCK_SIZE (64 * 1024)
#define FILL_WORD 0x5A5A5A5Au
#define PATTERN 0xA5000000u
#define GREEN 0xFF00FF00u
#define BACKGROUND 0x00FFFFFFu
#define LAYERS_PER_DRAW 682
#define ATTEMPTS 10
#define VERTICES_PER_DRAW (LAYERS_PER_DRAW * 6)

static unsigned int *color_mem, *depth_mem, *other_mem;
static SceGxmColorSurface color_surface, other_surface;
static SceGxmDepthStencilSurface depth_surface;
static SceGxmRenderTarget *target, *other_target;
static SceGxmFragmentProgram *program, *blended;
static volatile unsigned int *notifications;
static render_color_vertex layers[VERTICES_PER_DRAW];

static void fill_words(unsigned int *mem) {
    volatile unsigned int *words = mem;
    for (int i = 0; i < PIXELS; i++)
        words[i] = FILL_WORD;
}

static unsigned int *surface_block(const char *name) {
    int error = 0;
    unsigned int *mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINTF(error, "allocate the %s memory", name);
    if (mem == NULL)
        test_exit();
    return mem;
}

static int setup_color(SceGxmColorSurface *surface, unsigned int *mem) {
    return sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                  SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                  SIZE, mem);
}

static void setup(void) {
    color_mem = surface_block("color");
    depth_mem = surface_block("depth");
    other_mem = surface_block("other color");
    const int color = setup_color(&color_surface, color_mem), other = setup_color(&other_surface, other_mem);
    PRINT("set up the color surface", color);
    PRINT("set up the other color surface", other);
    const int depth = sceGxmDepthStencilSurfaceInit(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                                    SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, depth_mem, NULL);
    PRINT("set up the depth surface", depth);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    const int other_created = render_create_target(SIZE, SIZE, &other_target);
    PRINT("create the other render target", other_created);
    const SceGxmBlendInfo add = {
        .colorMask = SCE_GXM_COLOR_MASK_ALL,
        .colorFunc = SCE_GXM_BLEND_FUNC_ADD,
        .alphaFunc = SCE_GXM_BLEND_FUNC_ADD,
        .colorSrc = SCE_GXM_BLEND_FACTOR_ONE,
        .colorDst = SCE_GXM_BLEND_FACTOR_ONE,
        .alphaSrc = SCE_GXM_BLEND_FACTOR_ONE,
        .alphaDst = SCE_GXM_BLEND_FACTOR_ONE,
    };
    program = render_color_program(NULL);
    PRINT("create the color program", program == NULL ? -1 : 0);
    blended = render_color_program(&add);
    PRINT("create the blended program", blended == NULL ? -1 : 0);
    if (color < 0 || other < 0 || depth < 0 || created < 0 || other_created < 0 || program == NULL || blended == NULL)
        test_exit();
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth_surface, 1.0f);
    sceGxmDepthStencilSurfaceSetBackgroundStencil(&depth_surface, 0);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    notifications = sceGxmGetNotificationRegion();
}

// draws * LAYERS_PER_DRAW blended layers over the square from min to max
static void draw_layers(int draws, float min, float max) {
    static const int corners[6][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    for (int i = 0; i < VERTICES_PER_DRAW; i++) {
        layers[i].x = corners[i % 6][0] ? max : min;
        layers[i].y = corners[i % 6][1] ? max : min;
        layers[i].z = 0.25f;
        layers[i].color = 0x01010101u;
    }
    for (int i = 0; i < draws; i++)
        render_colored(blended, SCE_GXM_PRIMITIVE_TRIANGLES, layers, VERTICES_PER_DRAW);
}

static int begin_tested(void) {
    const int begin = render_begin_surface(target, NULL, &color_surface, &depth_surface, SIZE, SIZE);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    return begin;
}

static int in_last_tile(int i) {
    return i % SIZE >= SIZE - TILE && i / SIZE >= SIZE - TILE;
}

static void cpu_writes(int skip_last_tile) {
    volatile unsigned int *color = color_mem, *depth = depth_mem;
    for (int i = 0; i < PIXELS; i++) {
        if (skip_last_tile && in_last_tile(i))
            continue;
        color[i] = PATTERN + (unsigned int)i;
        depth[i] = PATTERN + (unsigned int)i;
    }
}

// The counts of a surface, tiles (0, 0) to (touched - 1, touched - 1) being the touched ones
static void report(const char *name, const char *surface, const unsigned int *mem, unsigned int drawn,
                   const char *drawn_name, int touched, int skip_last_tile) {
    const volatile unsigned int *words = mem;
    int counts[2][4] = { { 0 } };
    for (int i = 0; i < PIXELS; i++) {
        if (skip_last_tile && in_last_tile(i))
            continue;
        const unsigned int word = words[i];
        const int in = i % SIZE < touched * TILE && i / SIZE < touched * TILE;
        counts[in][word == PATTERN + (unsigned int)i ? 0 : word == FILL_WORD ? 1 : word == drawn ? 2 : 3]++;
    }
    for (int in = 0; in < 2; in++) {
        const char *tiles = in ? "touched" : "untouched";
        PRINTF(counts[in][0], "%s: %s, %s tiles: words of the CPU", name, surface, tiles);
        PRINTF(counts[in][1], "%s: %s, %s tiles: fill words", name, surface, tiles);
        PRINTF(counts[in][2], "%s: %s, %s tiles: %s words", name, surface, tiles, drawn_name);
        PRINTF(counts[in][3], "%s: %s, %s tiles: other words", name, surface, tiles);
    }
}

static void prepare(SceGxmDepthStencilForceLoadMode load) {
    sceGxmDepthStencilSurfaceSetForceLoadMode(&depth_surface, load);
    fill_words(color_mem);
    fill_words(depth_mem);
    for (int i = 0; i < 3; i++)
        notifications[i] = 0;
}

// What a case's run gives, printed only after its reads and writes, since a print takes long enough
// for the GPU to end the scene
typedef struct run_results {
    int other_begin, other_end, wait, begin, end, stored;
    unsigned int before, after;
} run_results;

static run_results run_queued(SceGxmDepthStencilForceLoadMode load) {
    run_results r = { 0 };
    prepare(load);
    const SceGxmNotification vertex = { notifications, 1 }, fragment = { notifications + 1, 1 };
    r.other_begin = render_begin_surface(other_target, NULL, &other_surface, NULL, SIZE, SIZE);
    draw_layers(6, 0, SIZE);
    r.other_end = sceGxmEndScene(render_context, &vertex, &fragment);
    // The next scene takes the same vertex memory, so the vertex work must be done
    r.wait = r.other_end < 0 ? r.other_end : sceGxmNotificationWait(&vertex);
    r.begin = begin_tested();
    render_rect(program, 8, 8, 56, 56, 0.5f, GREEN);
    r.end = sceGxmEndScene(render_context, NULL, NULL);
    r.before = notifications[1];
    cpu_writes(0);
    r.after = notifications[1];
    sceGxmFinish(render_context);
    return r;
}

static void queued_case(const char *name, SceGxmDepthStencilForceLoadMode load) {
    run_results r = run_queued(load);
    for (int i = 1; i < ATTEMPTS && r.after != 0; i++)
        r = run_queued(load);
    PRINTF(r.other_begin, "%s: begin the other scene", name);
    PRINTF(r.other_end, "%s: end the other scene", name);
    PRINTF(r.wait, "%s: wait for its vertex notification", name);
    PRINTF(r.begin, "%s: begin the scene", name);
    PRINTF(r.end, "%s: end the scene", name);
    PRINTF(r.before, "%s: the other scene's notification before the CPU writes", name);
    PRINTF(r.after, "%s: the other scene's notification after the CPU writes", name);
    report(name, "color", color_mem, GREEN, "green", 2, 0);
    report(name, "depth", depth_mem, BACKGROUND, "background", 2, 0);
}

// Whether every word of tile (0, 0) changed in both surfaces
static int first_tile_stored(void) {
    const volatile unsigned int *color = color_mem, *depth = depth_mem;
    for (int y = 0; y < TILE; y++)
        for (int x = 0; x < TILE; x++)
            if (color[y * SIZE + x] == FILL_WORD || depth[y * SIZE + x] == FILL_WORD)
                return 0;
    return 1;
}

static run_results run_running(void) {
    run_results r = { 0 };
    prepare(SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    const SceGxmNotification fragment = { notifications + 2, 1 };
    r.begin = begin_tested();
    render_rect(program, 0, 0, TILE, TILE, 0.5f, GREEN);
    draw_layers(12, SIZE - TILE, SIZE);
    r.end = sceGxmEndScene(render_context, NULL, &fragment);
    // A scene that ended without the store ends the loop too
    while (r.end >= 0 && !first_tile_stored() && notifications[2] == 0)
        ;
    r.stored = first_tile_stored();
    r.before = notifications[2];
    cpu_writes(1);
    r.after = notifications[2];
    sceGxmFinish(render_context);
    return r;
}

static void running_case(const char *name) {
    run_results r = run_running();
    for (int i = 1; i < ATTEMPTS && (r.after != 0 || !r.stored); i++)
        r = run_running();
    PRINTF(r.begin, "%s: begin the scene", name);
    PRINTF(r.end, "%s: end the scene", name);
    PRINTF(r.stored, "%s: tile (0, 0) stored before the CPU writes", name);
    PRINTF(r.before, "%s: the scene's notification before the CPU writes", name);
    PRINTF(r.after, "%s: the scene's notification after the CPU writes", name);
    report(name, "color", color_mem, GREEN, "green", 1, 1);
    report(name, "depth", depth_mem, BACKGROUND, "background", 1, 1);
}

int main(void) {
    const int init = render_init();
    PRINT("set up rendering", init);
    if (init < 0)
        test_exit();
    setup();
    queued_case("queued, depth load off", SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    queued_case("queued, depth load on", SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    running_case("running");
    test_exit();
    return 0;
}
