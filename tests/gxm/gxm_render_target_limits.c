// How many render targets libgxm makes before a create fails, what sceGxmGetRenderTargetMemSize and
// sceGxmCreateRenderTarget give for macrotile sync targets, and which valid regions sceGxmBeginScene
// takes with a macrotile sync target. Macrotile sync is flag 0x2, with the macrotile count across in
// bits 8 to 11 and the count down in bits 12 to 15. Every render target has driverMemBlock -1 and
// no multisampling. render_init sets up libgxm and makes one render target of its own, which stays.
// Main memory is the size_user of sceKernelGetFreeMemorySize.
// The steps, in order:
// - the limit: 32 by 32 render targets with one scene per frame are made until a create fails, at
//   most 128. The render target of render_init counts toward the limit too. It prints how many were
//   made, whether the cap stopped it, the failing error, how much less main memory is free than
//   before the first create with all of them alive, and the error of one more create. With all of
//   them alive it prints the create of a macrotile sync target of 256 by 256 with 2 by 2
//   macrotiles, then the create of one with 1 by 1 macrotiles at 512 by 512, a macrotile count
//   the sizes step refuses, and the destroy of each one that is made. Then the first one is
//   destroyed and two more creates are printed, all are destroyed with the count of failed
//   destroys printed, a new 32 by 32 render target is made and destroyed, and how much less main
//   memory is free than before the first create is printed.
// - the sizes: for each set of flags and size, the size call result or size, the create result
//   and, for a render target that was made, its destroy. With 1536 by 512: no flags, then 2 by 1,
//   3 by 1, 2 by 2, 3 by 2, 4 by 2 and 4 by 4 macrotiles. Then 1 by 4 at 1024 by 512, 4 by 1 at 512
//   by 1024, 1 by 1 at 512 by 512, 5 by 1 at 640 by 128, 0 by 2 at 512 by 256, 2 by 2 at 960 by
//   544, 4 by 4 at 512 by 512 and at 4096 by 4096, 2 by 2 at 256 by 256, and no flags at 256 by 256
//   and at 512 by 512.
// - the scenes: a linear A8B8G8R8 color surface of 256 by 256 pixels with a stride of 256, at the
//   base of a 256 KiB USER_RW_UNCACHE block mapped with READ and WRITE, drawn through a 256 by 256
//   render target with no flags and one with 2 by 2 macrotiles. The valid regions, after none, are
//   (255, 255), (127, 127), (127, 255) and (255, 127) for both render targets, then (256, 255) for
//   the one with no flags, and (255, 254) and (254, 255) for the macrotile one. For each render
//   target and each valid region, the CPU writes 0 to the surface, then a scene draws four
//   rectangles, one per 128 by 128 quarter in the order top left in red 0xFF0000FF, bottom left in
//   green 0xFF00FF00, top right in blue 0xFFFF0000 and bottom right in white 0xFFFFFFFF. Each case
//   prints the begin result, the render result, the count of pixels of each quarter that hold its
//   color, and the counts of pixels that are 0 and that are anything else. When the begin fails,
//   the draws, the render and the counts are skipped.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define KIB 0x400

// The macrotile sync flag, which takes the macrotile counts in bits 8 to 15
#define MACROTILE_SYNC 0x2
// The most small render targets the limit step makes
#define MAX_TARGETS 128
#define SMALL 32

#define SIDE 256
#define HALF (SIDE / 2)
#define PIXELS (SIDE * SIDE)
#define BLOCK_BYTES (256 * KIB)

#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u
#define WHITE 0xFFFFFFFFu

static SceGxmRenderTarget *targets[MAX_TARGETS];
static SceGxmFragmentProgram *program;
static volatile unsigned int *pixels;
static SceGxmColorSurface surface;

// Macrotile sync with the macrotile counts across and down
static unsigned int split(unsigned int x, unsigned int y) {
    return MACROTILE_SYNC | (x << 8) | (y << 12);
}

static SceGxmRenderTargetParams target_params(unsigned int flags, unsigned int width, unsigned int height) {
    SceGxmRenderTargetParams params = { 0 };
    params.flags = flags;
    params.width = width;
    params.height = height;
    params.scenesPerFrame = 1;
    params.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
    params.multisampleLocations = 0;
    params.driverMemBlock = -1;
    return params;
}

static int create(unsigned int flags, unsigned int width, unsigned int height, SceGxmRenderTarget **target) {
    const SceGxmRenderTargetParams params = target_params(flags, width, height);
    return sceGxmCreateRenderTarget(&params, target);
}

static unsigned int free_main(void) {
    SceKernelFreeMemorySizeInfo info = { .size = sizeof(info) };
    sceKernelGetFreeMemorySize(&info);
    return info.size_user;
}

// Makes a render target, prints the result and destroys one that was made
static void create_once(const char *what, unsigned int flags, unsigned int width, unsigned int height) {
    SceGxmRenderTarget *target = NULL;
    const int created = create(flags, width, height, &target);
    PRINTF(created, "%s: create", what);
    if (created == 0)
        PRINTF(sceGxmDestroyRenderTarget(target), "%s: destroy it", what);
}

static void limit(void) {
    const unsigned int start = free_main();
    int made = 0;
    int failed = 0;
    while (made < MAX_TARGETS) {
        failed = create(0, SMALL, SMALL, &targets[made]);
        if (failed != 0)
            break;
        made++;
    }
    PRINT("limit: render targets made", made);
    PRINT("limit: stopped at the cap", made == MAX_TARGETS);
    PRINT("limit: the failing create", failed);
    PRINT("limit: main memory taken with all of them alive", start - free_main());
    if (made == 0)
        return;
    SceGxmRenderTarget *extra = NULL;
    const int again = create(0, SMALL, SMALL, &extra);
    PRINT("limit: one more create", again);
    if (again == 0)
        sceGxmDestroyRenderTarget(extra);
    create_once("limit: a 2 by 2 macrotile target", split(2, 2), SIDE, SIDE);
    create_once("limit: a 1 by 1 macrotile target", split(1, 1), 512, 512);

    PRINT("limit: destroy the first one", sceGxmDestroyRenderTarget(targets[0]));
    const int refill = create(0, SMALL, SMALL, &targets[0]);
    PRINT("limit: create after the destroy", refill);
    const int past = create(0, SMALL, SMALL, &extra);
    PRINT("limit: create after that", past);
    if (past == 0)
        sceGxmDestroyRenderTarget(extra);

    int destroy_failed = 0;
    for (int i = refill == 0 ? 0 : 1; i < made; i++) {
        if (sceGxmDestroyRenderTarget(targets[i]) != 0)
            destroy_failed++;
    }
    PRINT("limit: destroys that failed", destroy_failed);
    create_once("limit: a new one after destroying them all", 0, SMALL, SMALL);
    PRINT("limit: main memory taken after destroying them all", start - free_main());
}

// Prints the size call result for the flags and size, then the create
static void sized(unsigned int flags, unsigned int width, unsigned int height) {
    char what[64];
    sceClibSnprintf(what, sizeof(what), "flags 0x%04X, %u by %u", flags, width, height);
    const SceGxmRenderTargetParams params = target_params(flags, width, height);
    unsigned int size = 0;
    const int got = sceGxmGetRenderTargetMemSize(&params, &size);
    PRINTF(got == 0 ? size : (unsigned int)got, "%s: %s", what, got == 0 ? "the size" : "the size error");
    create_once(what, flags, width, height);
}

static void sizes(void) {
    sized(0, 1536, 512);
    sized(split(2, 1), 1536, 512);
    sized(split(3, 1), 1536, 512);
    sized(split(2, 2), 1536, 512);
    sized(split(3, 2), 1536, 512);
    sized(split(4, 2), 1536, 512);
    sized(split(4, 4), 1536, 512);
    sized(split(1, 4), 1024, 512);
    sized(split(4, 1), 512, 1024);
    sized(split(1, 1), 512, 512);
    sized(split(5, 1), 640, 128);
    sized(split(0, 2), 512, 256);
    sized(split(2, 2), 960, 544);
    sized(split(4, 4), 512, 512);
    sized(split(4, 4), 4096, 4096);
    sized(split(2, 2), SIDE, SIDE);
    sized(0, SIDE, SIDE);
    sized(0, 512, 512);
}

// Returns how many pixels of the quarter at (x0, y0) hold color
static int count_quarter(unsigned int x0, unsigned int y0, unsigned int color) {
    int count = 0;
    for (unsigned int y = y0; y < y0 + HALF; y++) {
        for (unsigned int x = x0; x < x0 + HALF; x++) {
            if (pixels[y * SIDE + x] == color)
                count++;
        }
    }
    return count;
}

static int count_other(void) {
    int count = 0;
    for (unsigned int i = 0; i < PIXELS; i++) {
        const unsigned int word = pixels[i];
        if (word != 0 && word != RED && word != GREEN && word != BLUE && word != WHITE)
            count++;
    }
    return count;
}

static int count_zero(void) {
    int count = 0;
    for (unsigned int i = 0; i < PIXELS; i++) {
        if (pixels[i] == 0)
            count++;
    }
    return count;
}

// Runs one scene on target with the valid region, or with none for NULL
static void scene(const char *name, SceGxmRenderTarget *target, const SceGxmValidRegion *region) {
    char what[64];
    if (region)
        sceClibSnprintf(what, sizeof(what), "%s, region (%u, %u)", name, (unsigned)region->xMax,
                        (unsigned)region->yMax);
    else
        sceClibSnprintf(what, sizeof(what), "%s, no region", name);
    for (unsigned int i = 0; i < PIXELS; i++)
        pixels[i] = 0;

    const int begin = render_begin_surface(target, region, &surface, NULL, SIDE, SIDE);
    PRINTF(begin, "%s: begin scene", what);
    if (begin != 0) {
        // Clears the error the render helpers keep, so the next case starts clean
        render_end_surface();
        return;
    }
    // One rectangle per 128 by 128 quarter, which is one macrotile of the 2 by 2 target
    render_rect(program, 0, 0, HALF, HALF, 0.5f, RED);
    render_rect(program, 0, HALF, HALF, SIDE, 0.5f, GREEN);
    render_rect(program, HALF, 0, SIDE, HALF, 0.5f, BLUE);
    render_rect(program, HALF, HALF, SIDE, SIDE, 0.5f, WHITE);
    PRINTF(render_end_surface(), "%s: render", what);
    PRINTF(count_quarter(0, 0, RED), "%s: top left red pixels", what);
    PRINTF(count_quarter(0, HALF, GREEN), "%s: bottom left green pixels", what);
    PRINTF(count_quarter(HALF, 0, BLUE), "%s: top right blue pixels", what);
    PRINTF(count_quarter(HALF, HALF, WHITE), "%s: bottom right white pixels", what);
    PRINTF(count_zero(), "%s: 0 pixels", what);
    PRINTF(count_other(), "%s: other pixels", what);
}

// The valid regions both render targets take, then the ones for each of them
static const SceGxmValidRegion shared_regions[] = { { 255, 255 }, { 127, 127 }, { 127, 255 }, { 255, 127 } };
static const SceGxmValidRegion plain_regions[] = { { 256, 255 } };
static const SceGxmValidRegion tiles_regions[] = { { 255, 254 }, { 254, 255 } };

static void scenes(const char *name, SceGxmRenderTarget *target, const SceGxmValidRegion *own,
                   unsigned int own_count) {
    scene(name, target, NULL);
    for (unsigned int i = 0; i < sizeof(shared_regions) / sizeof(shared_regions[0]); i++)
        scene(name, target, &shared_regions[i]);
    for (unsigned int i = 0; i < own_count; i++)
        scene(name, target, &own[i]);
}

static void scene_cases(void) {
    int error = 0;
    void *block = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("scenes: make the surface memory", error);
    if (block == NULL)
        return;
    pixels = block;
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                            SIDE, SIDE, SIDE, block);
    PRINT("scenes: color surface init", init);

    SceGxmRenderTarget *plain = NULL, *tiles = NULL;
    const int plain_created = create(0, SIDE, SIDE, &plain);
    PRINT("scenes: make the render target with no flags", plain_created);
    const int tiles_created = create(split(2, 2), SIDE, SIDE, &tiles);
    PRINT("scenes: make the render target with 2 by 2 macrotiles", tiles_created);

    if (init == 0 && plain_created == 0)
        scenes("no flags", plain, plain_regions, sizeof(plain_regions) / sizeof(plain_regions[0]));
    if (init == 0 && tiles_created == 0)
        scenes("2 by 2 macrotiles", tiles, tiles_regions, sizeof(tiles_regions) / sizeof(tiles_regions[0]));

    if (tiles_created == 0)
        PRINT("scenes: destroy the macrotile render target", sceGxmDestroyRenderTarget(tiles));
    if (plain_created == 0)
        PRINT("scenes: destroy the render target with no flags", sceGxmDestroyRenderTarget(plain));
    const SceUID uid = sceKernelFindMemBlockByAddr(block, 0);
    PRINT("scenes: unmap the surface memory", sceGxmUnmapMemory(block));
    PRINT("scenes: free the surface memory", sceKernelFreeMemBlock(uid));
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    program = render_color_program(NULL);
    PRINT("make the color program", program != NULL);
    if (program == NULL)
        test_exit();

    limit();
    sizes();
    scene_cases();
    test_exit();
    return 0;
}
