// Checks which pixels of a linear color surface the GPU writes to memory when a scene covers only part
// of it. The surface is A8B8G8R8, 128 by 64 pixels with a stride of 128, at the base of a 64 KiB
// USER_RW_UNCACHE block. Before each case the whole block holds a unique pattern word per index, so
// a pixel shows whether the GPU wrote it, and the words past the surface show whether it wrote there.
// Each case prints the pixel counts, an 8 by 8 block map of the surface and the changed words past it.
// The cases, with green 0xFF00FF00 as the drawn color unless said:
// 1 "no draws": a scene with no draws
// 2 "rect": a rectangle from (20, 12) to (52, 36)
// 3 "rect over tiles": a rectangle from (30, 30) to (34, 34)
// 4 "valid region": a full rectangle with a valid region of xMax 63 and yMax 31
// 5 "region clip outside": a full rectangle with a region clip of outside (32, 16) to (95, 47)
// 6 "region clip inside": the same with a region clip of inside
// 7 "surface clip": a full rectangle on a copy of the surface with a surface clip of (32, 16) to (95, 47)
// 8 "clear": a clear to green
// 9 "narrow surface": a clear to green on a 100 by 50 surface with a stride of 128 on the same block,
//   mapped over the full 128 by 64 area so the padding shows
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SURFACE_W 128
#define SURFACE_H 64
#define SURFACE_WORDS (SURFACE_W * SURFACE_H)
#define BLOCK_BYTES (64 * 1024)
#define BLOCK_WORDS (BLOCK_BYTES / 4)
#define NARROW_W 100
#define NARROW_H 50
#define TILE 8
#define GREEN 0xFF00FF00u

static void *block;
static volatile unsigned int *words;
static SceGxmColorSurface surface;
static SceGxmColorSurface narrow;
static SceGxmRenderTarget *target;
static SceGxmRenderTarget *narrow_target;
static SceGxmFragmentProgram *program;
// The class of each pixel of the surface, from classify_all()
static char classes[SURFACE_WORDS];

static unsigned int pattern(unsigned int i) {
    return 0xA5000000u | i;
}

// Fills the whole block with a unique word per index, with 32-bit stores
static void fill_pattern(void) {
    for (unsigned int i = 0; i < BLOCK_WORDS; i++)
        words[i] = pattern(i);
}

// Returns the class of the pixel at word index i, given the color drawn over it
static char classify(unsigned int i, unsigned int drawn) {
    const unsigned int word = words[i];
    if (word == pattern(i))
        return 'P';
    if (word == drawn)
        return 'D';
    if (word == 0)
        return '0';
    return 'X';
}

static void classify_all(unsigned int drawn) {
    for (unsigned int i = 0; i < SURFACE_WORDS; i++)
        classes[i] = classify(i, drawn);
}

static int count_class(char wanted) {
    int count = 0;
    for (unsigned int i = 0; i < SURFACE_WORDS; i++) {
        if (classes[i] == wanted)
            count++;
    }
    return count;
}

// Returns the class of an 8 by 8 block, or '+' when its pixels differ
static char block_class(unsigned int row, unsigned int col) {
    const unsigned int top = row * TILE * SURFACE_W + col * TILE;
    const char first = classes[top];
    for (unsigned int dy = 0; dy < TILE; dy++) {
        for (unsigned int dx = 0; dx < TILE; dx++) {
            if (classes[top + dy * SURFACE_W + dx] != first)
                return '+';
        }
    }
    return first;
}

// Prints the block map of the surface, one line per row of blocks
static void print_map(const char *name) {
    for (unsigned int row = 0; row < SURFACE_H / TILE; row++) {
        char cells[SURFACE_W / TILE + 1];
        char line[64];
        for (unsigned int col = 0; col < SURFACE_W / TILE; col++)
            cells[col] = block_class(row, col);
        cells[SURFACE_W / TILE] = '\0';
        const int len = sceClibSnprintf(line, sizeof(line), "%s map row %u: %s\n", name, row, cells);
        test_output(line, len < (int)sizeof(line) ? len : (int)sizeof(line) - 1);
    }
}

// Returns how many words past the surface no longer hold their pattern
static int words_past_changed(void) {
    int changed = 0;
    for (unsigned int i = SURFACE_WORDS; i < BLOCK_WORDS; i++) {
        if (words[i] != pattern(i))
            changed++;
    }
    return changed;
}

// Prints the counts, the map and the changed words after a case, given its render result
static void report(const char *name, unsigned int drawn, int result) {
    classify_all(drawn);
    PRINTF(result, "%s: render", name);
    PRINTF(count_class('P'), "%s: P pixels", name);
    PRINTF(count_class('D'), "%s: D pixels", name);
    PRINTF(count_class('0'), "%s: 0 pixels", name);
    PRINTF(count_class('X'), "%s: X pixels", name);
    print_map(name);
    PRINTF(words_past_changed(), "%s: words past the surface changed", name);
}

// Ends the scene of a case, then reports what it wrote
static void finish_case(const char *name, unsigned int drawn) {
    const int result = render_end_surface();
    report(name, drawn, result);
}

// Refills the block, then starts a scene. The region clip is reset, so no case keeps the clip of another.
static void begin_case(SceGxmRenderTarget *render_target, const SceGxmValidRegion *region,
                       const SceGxmColorSurface *color, unsigned int width, unsigned int height) {
    fill_pattern();
    render_begin_surface(render_target, region, color, NULL, width, height);
    sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_NONE, 0, 0, 0, 0);
}

// Sets up a color surface of width by height pixels on the block, with the stride of the surface
static int init_surface(SceGxmColorSurface *color, unsigned int width, unsigned int height) {
    return sceGxmColorSurfaceInit(color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                  SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width,
                                  height, SURFACE_W, block);
}

static void case_no_draws(void) {
    begin_case(target, NULL, &surface, SURFACE_W, SURFACE_H);
    finish_case("no draws", GREEN);
}

static void case_rect(void) {
    begin_case(target, NULL, &surface, SURFACE_W, SURFACE_H);
    render_rect(program, 20.0f, 12.0f, 52.0f, 36.0f, 0.5f, GREEN);
    finish_case("rect", GREEN);
}

static void case_rect_over_tiles(void) {
    begin_case(target, NULL, &surface, SURFACE_W, SURFACE_H);
    render_rect(program, 30.0f, 30.0f, 34.0f, 34.0f, 0.5f, GREEN);
    finish_case("rect over tiles", GREEN);
}

static void case_valid_region(void) {
    const SceGxmValidRegion region = { .xMax = 63, .yMax = 31 };
    begin_case(target, &region, &surface, SURFACE_W, SURFACE_H);
    render_rect(program, 0.0f, 0.0f, 128.0f, 64.0f, 0.5f, GREEN);
    finish_case("valid region", GREEN);
}

// Draws a full rectangle with a region clip of mode over (32, 16) to (95, 47)
static void case_region_clip(const char *name, SceGxmRegionClipMode mode) {
    begin_case(target, NULL, &surface, SURFACE_W, SURFACE_H);
    sceGxmSetRegionClip(render_context, mode, 32, 16, 95, 47);
    render_rect(program, 0.0f, 0.0f, 128.0f, 64.0f, 0.5f, GREEN);
    finish_case(name, GREEN);
}

static void case_surface_clip(void) {
    SceGxmColorSurface clipped = surface;
    sceGxmColorSurfaceSetClip(&clipped, 32, 16, 95, 47);
    begin_case(target, NULL, &clipped, SURFACE_W, SURFACE_H);
    render_rect(program, 0.0f, 0.0f, 128.0f, 64.0f, 0.5f, GREEN);
    finish_case("surface clip", GREEN);
}

static void case_clear(void) {
    begin_case(target, NULL, &surface, SURFACE_W, SURFACE_H);
    render_clear(GREEN);
    finish_case("clear", GREEN);
}

static void case_narrow_surface(void) {
    begin_case(narrow_target, NULL, &narrow, NARROW_W, NARROW_H);
    render_clear(GREEN);
    finish_case("narrow surface", GREEN);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    program = render_color_program(NULL);
    if (program == NULL)
        test_exit();

    int error = 0;
    block = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the surface memory", error);
    if (block == NULL)
        test_exit();
    words = block;

    const int init = init_surface(&surface, SURFACE_W, SURFACE_H);
    PRINT("color surface init", init);
    const int narrow_init = init_surface(&narrow, NARROW_W, NARROW_H);
    PRINT("narrow color surface init", narrow_init);
    const int created = render_create_target(SURFACE_W, SURFACE_H, &target);
    PRINT("render target create", created);
    const int narrow_created = render_create_target(NARROW_W, NARROW_H, &narrow_target);
    PRINT("narrow render target create", narrow_created);
    if (init < 0 || narrow_init < 0 || created < 0 || narrow_created < 0)
        test_exit();

    case_no_draws();
    case_rect();
    case_rect_over_tiles();
    case_valid_region();
    case_region_clip("region clip outside", SCE_GXM_REGION_CLIP_OUTSIDE);
    case_region_clip("region clip inside", SCE_GXM_REGION_CLIP_INSIDE);
    case_surface_clip();
    case_clear();
    case_narrow_surface();

    test_exit();
    return 0;
}
