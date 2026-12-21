// Checks what the CPU reads back from a color surface that the GPU wrote, when the surface memory is
// CPU cached, after the CPU wrote or read the same memory before the scene. The surface is A8B8G8R8
// linear, 128 by 64 pixels with a stride of 128 (32 KiB), drawn at the base of a 64 KiB block of each type, which
// the CDRAM block rounds up to 256 KiB.
// Before each scene every pixel holds the pattern word 0xA5000000 | pixel index, and the scene clears
// the surface to a flat color. After a case the output counts the pixels that hold the pattern, blue,
// red, zero and any other value. The cached cases show whether stale cache lines hide what the GPU
// wrote, and their output is kept only if it is the same on every run.
// The cases:
// - cached after a cpu write: a USER_RW block, written with the pattern, then cleared to blue
// - cached after a cpu read: the same block, read by the CPU, then cleared to red
// - cached after a second read: the same block, read by the CPU again with no scene in between
// - uncached after a cpu write: the first case on a USER_RW_UNCACHE block
// - cdram after a cpu write: the first case on a USER_CDRAM_RW block
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SURFACE_WIDTH 128u
#define SURFACE_HEIGHT 64u
#define SURFACE_PIXELS (SURFACE_WIDTH * SURFACE_HEIGHT)
#define BLOCK_SIZE (64u * 1024u)
#define PATTERN_BASE 0xA5000000u
#define BLUE 0xFFFF0000u
#define RED 0xFF0000FFu

static SceGxmRenderTarget *target;
static SceGxmColorSurface surface;
// The block the surface is drawn into, set by alloc_surface()
static void *memory;
// Holds the sum of the words the CPU read, so the reads are not optimized away
static volatile unsigned int read_sink;

// Allocates a block of type for the surface and prints the result, returning 1 when it worked
static int alloc_surface(unsigned int type, const char *name) {
    int error = 0;
    memory = render_surface_memory(type, BLOCK_SIZE, &error);
    PRINTF(error, "%s: allocate memory", name);
    return memory != NULL;
}

// Sets the color surface over the block and prints the result, returning the init result
static int prepare(const char *name) {
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                            SURFACE_WIDTH, SURFACE_HEIGHT, SURFACE_WIDTH, memory);
    PRINTF(init, "%s: color surface init", name);
    return init;
}

// Writes the pattern word of every pixel with 32-bit stores
static void write_pattern(void) {
    volatile unsigned int *words = memory;
    for (unsigned int i = 0; i < SURFACE_PIXELS; i++)
        words[i] = PATTERN_BASE | i;
}

// Reads every word with the CPU and keeps their sum in read_sink
static void read_all(void) {
    volatile unsigned int *words = memory;
    unsigned int sum = 0;
    for (unsigned int i = 0; i < SURFACE_PIXELS; i++)
        sum += words[i];
    read_sink = sum;
}

// The results of the calls of a scene, printed only after the surface was read
typedef struct scene_results {
    int begin, end;
} scene_results;

// Draws one scene that clears the surface to color and returns the result of each call
static scene_results scene(unsigned int color) {
    scene_results results;
    results.begin = render_begin_surface(target, NULL, &surface, NULL, SURFACE_WIDTH, SURFACE_HEIGHT);
    results.end = results.begin;
    if (results.begin >= 0) {
        render_clear(color);
        results.end = render_end_surface();
    }
    return results;
}

// Counts the pixels that hold the pattern, blue, red, zero and other values, then prints the results
// of the scene before it, if any, and the counts. Nothing prints before the surface is read, so no
// print between the scene and the reads touches the caches.
static void classify(const char *name, const scene_results *results) {
    volatile unsigned int *words = memory;
    unsigned int pattern = 0, blue = 0, red = 0, zero = 0, other = 0;
    for (unsigned int i = 0; i < SURFACE_PIXELS; i++) {
        const unsigned int word = words[i];
        if (word == (PATTERN_BASE | i))
            pattern++;
        else if (word == BLUE)
            blue++;
        else if (word == RED)
            red++;
        else if (word == 0)
            zero++;
        else
            other++;
    }
    if (results != NULL) {
        PRINTF(results->begin, "%s: begin scene", name);
        PRINTF(results->end, "%s: end scene", name);
    }
    PRINTF(pattern, "%s: pattern pixels", name);
    PRINTF(blue, "%s: blue pixels", name);
    PRINTF(red, "%s: red pixels", name);
    PRINTF(zero, "%s: zero pixels", name);
    PRINTF(other, "%s: other pixels", name);
}

// Writes the pattern, clears the surface to blue in a scene, and classifies what the CPU reads back.
// Returns the init result of the surface.
static int write_case(const char *name) {
    const int init = prepare(name);
    if (init < 0)
        return init;
    // Right before the scene, so no print in between touches the caches
    write_pattern();
    const scene_results results = scene(BLUE);
    classify(name, &results);
    return 0;
}

// Cases 1 to 3, which share one cached block: a write then a scene, a read then a scene, and a read
// with no scene
static void cached_cases(void) {
    if (write_case("cached after a cpu write") < 0)
        return;

    read_all();
    const scene_results results = scene(RED);
    classify("cached after a cpu read", &results);

    classify("cached after a second read", NULL);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    const int created = render_create_target(SURFACE_WIDTH, SURFACE_HEIGHT, &target);
    PRINT("create a render target", created);
    if (created < 0)
        test_exit();

    if (alloc_surface(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, "cached after a cpu write"))
        cached_cases();

    if (alloc_surface(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, "uncached after a cpu write"))
        write_case("uncached after a cpu write");

    if (alloc_surface(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, "cdram after a cpu write"))
        write_case("cdram after a cpu write");

    test_exit();
    return 0;
}
