// Checks whether the color surface clip and the valid region limit the pixels a draw writes and the
// rewrite of the 32 by 32 tiles a draw touches. Without a surface clip a draw rewrites each tile it
// touches, the undrawn pixels reloaded from memory and stored again, which shows on SE5M9M9M9_BGR,
// where the reload changes some values. On A8B8G8R8 a reload stores the same value, so those cases
// show only where the draw lands.
//
// The surfaces are linear, 64 by 64 pixels with a stride of 64, at the base of one 64 KiB
// USER_RW_UNCACHE block, drawn through one render target of 64 by 64 with no depth surface:
// - A8B8G8R8 with 32 bit output, drawn with the color program and UCHAR4 output. Before a case
//   every word i of the block gets 0xA5000000 | i, the pattern, and the draw color is green
//   0xFF00FF00.
// - SE5M9M9M9_BGR with 64 bit output, drawn with the color program, HALF4 output and every channel
//   masked out. Before a case every word of the block gets 0x80040201, the pattern, which a reload
//   turns into 0x44020100. The draw writes no color, so these cases have no drawn pixels and print
//   no draw color counts.
// A clip case runs on a copy of the surface with a surface clip, its min and max pixels inclusive.
// The small clip is (8, 8) to (23, 23), all in tile (0, 0). The wide clip is (8, 8) to (39, 39) and
// has pixels in all 4 tiles. A valid region case begins its scene with a valid region. The region
// of xMax 47 and yMax 47 ends inside tile (1, 1) on both axes. The region of xMax 31 and yMax 47
// ends at the edge of tile column 0 on x and inside tile row 1 on y. Each scene sets the region clip
// to none right after it begins, except in case "c2", then draws one rectangle. A rectangle from
// (x0, y0) to (x1, y1) has its edges there and covers the pixels x0 to x1 - 1 and y0 to y1 - 1.
// The cases:
// - "a clip": A8B8G8R8 with the small clip, a rectangle from (4, 4) to (12, 12)
// - "b clip masked": SE5M9M9M9 with the small clip, the masked rectangle from (4, 4) to (12, 12)
// - "b2 clip masked outside": SE5M9M9M9 with the small clip, the masked rectangle from (26, 26) to
//   (30, 30), in tile (0, 0) but outside the clip. This shows whether a draw with no pixels in the
//   clip still rewrites the clip area of its tile.
// - "b3 wide clip masked": SE5M9M9M9 with the wide clip, the masked rectangle from (4, 4) to
//   (12, 12) in tile (0, 0). This shows whether the clip areas of the other tiles, which no draw
//   touches, are rewritten too.
// - "c valid region": A8B8G8R8 with the region of xMax 47, a rectangle from (36, 36) to (60, 60)
// - "c2 valid region default clip": the same as "c" but the scene keeps the region clip that begin
//   scene sets
// - "d valid region masked": SE5M9M9M9 with the region of xMax 47, the masked rectangle from
//   (36, 36) to (60, 60)
// - "e tile valid region": A8B8G8R8 with the region of xMax 31, a rectangle from (20, 20) to
//   (60, 60), which crosses the region edge on both axes
// - "f tile valid region masked": SE5M9M9M9 with the region of xMax 31, the masked rectangle from
//   (20, 20) to (60, 60)
//
// The test first prints the result of each setup call and stops when one fails. Each case prints its
// begin scene and render results, then, read after the scene ended:
// - for each 32 by 32 tile, split into the pixels inside the clip or valid region of the case and
//   the ones outside it, how many words changed, on A8B8G8R8 how many hold the draw color, and how
//   many still hold the pattern, with the part size in the label. A part with no pixels is skipped.
// - the first 3 distinct changed values of the surface in memory order, each with how many words
//   hold it, then how many changed words hold any other value
// - how many words past the surface changed
// - the words of a few sample pixels
// Last it prints the results of destroying the render target and unmapping and freeing the block.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 64
#define HEIGHT 64
#define STRIDE 64
#define SURFACE_WORDS (STRIDE * HEIGHT)
#define BLOCK_BYTES (64 * 1024)
#define BLOCK_WORDS (BLOCK_BYTES / 4)
#define TILE 32
#define TILES_X (WIDTH / TILE)
#define TILES_Y (HEIGHT / TILE)
#define MAX_VALUES 3
#define PATTERN_TAG 0xA5000000u
#define GREEN 0xFF00FF00u
// The color the masked program is given, never written
#define GRAY 0xFF808080u
// The SE5M9M9M9 pattern word
#define SE_PATTERN 0x80040201u

#define F(name) SCE_GXM_BLEND_FACTOR_##name
#define FN(name) SCE_GXM_BLEND_FUNC_##name

enum format { FORMAT_A8B8G8R8, FORMAT_SE5M9M9M9 };

// A rectangle of pixels, its min and max inclusive
struct box {
    const char *name;
    int x0, y0, x1, y1;
};

struct point {
    int x, y;
};

struct clip_case {
    const char *name;
    enum format format;
    // The surface clip, or NULL for none
    const struct box *clip;
    const SceGxmValidRegion *region;
    // The pixels the tile counts split by, the clip or the valid region
    const struct box *box;
    // Whether the scene keeps the region clip begin scene sets
    int default_region_clip;
    float x0, y0, x1, y1;
    const struct point *samples;
    int sample_count;
};

static const struct box clip_box = { "the clip", 8, 8, 23, 23 };
static const struct box wide_clip_box = { "the clip", 8, 8, 39, 39 };
static const struct box region_box = { "the valid region", 0, 0, 47, 47 };
static const struct box tile_region_box = { "the valid region", 0, 0, 31, 47 };
static const SceGxmValidRegion region_47 = { .xMax = 47, .yMax = 47 };
static const SceGxmValidRegion region_31 = { .xMax = 31, .yMax = 47 };

static const struct point clip_samples[] = {
    { 4, 4 }, { 7, 7 }, { 8, 8 }, { 11, 11 }, { 12, 12 }, { 23, 23 }, { 24, 24 }, { 31, 31 }, { 32, 32 },
};
static const struct point outside_samples[] = {
    { 8, 8 }, { 23, 23 }, { 24, 24 }, { 25, 25 }, { 26, 26 }, { 29, 29 }, { 30, 30 }, { 31, 31 }, { 32, 32 },
};
static const struct point wide_clip_samples[] = {
    { 4, 4 }, { 7, 7 }, { 8, 8 }, { 12, 12 }, { 31, 31 }, { 32, 8 }, { 8, 32 }, { 39, 39 }, { 40, 40 },
};
static const struct point region_samples[] = {
    { 20, 20 }, { 56, 20 }, { 36, 36 }, { 47, 47 }, { 48, 47 }, { 47, 48 }, { 48, 48 }, { 59, 59 }, { 60, 60 },
    { 63, 63 },
};
static const struct point tile_region_samples[] = {
    { 20, 20 }, { 31, 20 }, { 32, 20 }, { 31, 47 }, { 31, 48 }, { 20, 59 }, { 31, 59 }, { 32, 59 }, { 59, 59 },
    { 63, 63 },
};

#define SAMPLES(list) list, sizeof(list) / sizeof(list[0])

static const struct clip_case cases[] = {
    { "a clip", FORMAT_A8B8G8R8, &clip_box, NULL, &clip_box, 0, 4, 4, 12, 12, SAMPLES(clip_samples) },
    { "b clip masked", FORMAT_SE5M9M9M9, &clip_box, NULL, &clip_box, 0, 4, 4, 12, 12, SAMPLES(clip_samples) },
    { "b2 clip masked outside", FORMAT_SE5M9M9M9, &clip_box, NULL, &clip_box, 0, 26, 26, 30, 30,
      SAMPLES(outside_samples) },
    { "b3 wide clip masked", FORMAT_SE5M9M9M9, &wide_clip_box, NULL, &wide_clip_box, 0, 4, 4, 12, 12,
      SAMPLES(wide_clip_samples) },
    { "c valid region", FORMAT_A8B8G8R8, NULL, &region_47, &region_box, 0, 36, 36, 60, 60, SAMPLES(region_samples) },
    { "c2 valid region default clip", FORMAT_A8B8G8R8, NULL, &region_47, &region_box, 1, 36, 36, 60, 60,
      SAMPLES(region_samples) },
    { "d valid region masked", FORMAT_SE5M9M9M9, NULL, &region_47, &region_box, 0, 36, 36, 60, 60,
      SAMPLES(region_samples) },
    { "e tile valid region", FORMAT_A8B8G8R8, NULL, &region_31, &tile_region_box, 0, 20, 20, 60, 60,
      SAMPLES(tile_region_samples) },
    { "f tile valid region masked", FORMAT_SE5M9M9M9, NULL, &region_31, &tile_region_box, 0, 20, 20, 60, 60,
      SAMPLES(tile_region_samples) },
};

static volatile unsigned int *words;
static SceGxmColorSurface surfaces[2];
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *flat_program, *masked_program;

// The word index i holds before a case on a surface of format
static unsigned int pattern(enum format format, unsigned int i) {
    return format == FORMAT_A8B8G8R8 ? PATTERN_TAG | i : SE_PATTERN;
}

static void fill(enum format format) {
    for (unsigned int i = 0; i < BLOCK_WORDS; i++)
        words[i] = pattern(format, i);
}

static int in_box(const struct box *box, int x, int y) {
    return x >= box->x0 && x <= box->x1 && y >= box->y0 && y <= box->y1;
}

// Prints the counts of one part of tile (tx, ty), the pixels inside the box or the ones outside it
static void report_tile_part(const struct clip_case *c, int tx, int ty, int inside) {
    int total = 0, changed = 0, drawn = 0, kept = 0;
    for (int y = ty * TILE; y < ty * TILE + TILE; y++) {
        for (int x = tx * TILE; x < tx * TILE + TILE; x++) {
            if (in_box(c->box, x, y) != inside)
                continue;
            const unsigned int i = y * STRIDE + x;
            const unsigned int word = words[i];
            total++;
            changed += word != pattern(c->format, i);
            drawn += word == GREEN;
            kept += word == pattern(c->format, i);
        }
    }
    if (total == 0)
        return;
    const char *part = inside ? "inside" : "outside";
    PRINTF(changed, "%s: tile (%d, %d) %s %s, changed of %d", c->name, tx, ty, part, c->box->name, total);
    if (c->format == FORMAT_A8B8G8R8)
        PRINTF(drawn, "%s: tile (%d, %d) %s %s, draw color of %d", c->name, tx, ty, part, c->box->name, total);
    PRINTF(kept, "%s: tile (%d, %d) %s %s, pattern of %d", c->name, tx, ty, part, c->box->name, total);
}

// Prints the first distinct changed values of the surface with their counts, then the rest
static void report_values(const struct clip_case *c) {
    unsigned int values[MAX_VALUES];
    int counts[MAX_VALUES] = { 0 };
    int value_count = 0, rest = 0;
    for (unsigned int i = 0; i < SURFACE_WORDS; i++) {
        const unsigned int word = words[i];
        if (word == pattern(c->format, i))
            continue;
        int found = 0;
        for (int k = 0; k < value_count && !found; k++) {
            if (values[k] == word) {
                counts[k]++;
                found = 1;
            }
        }
        if (found)
            continue;
        if (value_count < MAX_VALUES) {
            values[value_count] = word;
            counts[value_count] = 1;
            value_count++;
        } else {
            rest++;
        }
    }
    for (int k = 0; k < value_count; k++) {
        PRINTF(values[k], "%s: changed value %d", c->name, k + 1);
        PRINTF(counts[k], "%s: words with changed value %d", c->name, k + 1);
    }
    PRINTF(rest, "%s: changed words with other values", c->name);
}

static int words_past_changed(enum format format) {
    int changed = 0;
    for (unsigned int i = SURFACE_WORDS; i < BLOCK_WORDS; i++)
        changed += words[i] != pattern(format, i);
    return changed;
}

static void report(const struct clip_case *c) {
    for (int ty = 0; ty < TILES_Y; ty++) {
        for (int tx = 0; tx < TILES_X; tx++) {
            report_tile_part(c, tx, ty, 1);
            report_tile_part(c, tx, ty, 0);
        }
    }
    report_values(c);
    PRINTF(words_past_changed(c->format), "%s: words past the surface changed", c->name);
    for (int k = 0; k < c->sample_count; k++) {
        const struct point *p = &c->samples[k];
        PRINTF(words[p->y * STRIDE + p->x], "%s: pixel (%d, %d)", c->name, p->x, p->y);
    }
}

static void run_case(const struct clip_case *c) {
    SceGxmColorSurface surface = surfaces[c->format];
    if (c->clip != NULL)
        sceGxmColorSurfaceSetClip(&surface, c->clip->x0, c->clip->y0, c->clip->x1, c->clip->y1);
    SceGxmFragmentProgram *program = c->format == FORMAT_A8B8G8R8 ? flat_program : masked_program;
    const unsigned int color = c->format == FORMAT_A8B8G8R8 ? GREEN : GRAY;
    fill(c->format);
    const int begin = render_begin_surface(target, c->region, &surface, NULL, WIDTH, HEIGHT);
    if (begin >= 0) {
        if (!c->default_region_clip)
            sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_NONE, 0, 0, 0, 0);
        render_rect(program, c->x0, c->y0, c->x1, c->y1, 0.5f, color);
    }
    const int result = render_end_surface();
    PRINTF(begin, "%s: begin scene", c->name);
    PRINTF(result, "%s: render", c->name);
    if (begin >= 0)
        report(c);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    flat_program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("make the color program", error);
    if (flat_program == NULL)
        test_exit();
    static const SceGxmBlendInfo masked = { SCE_GXM_COLOR_MASK_NONE, FN(NONE), FN(NONE), F(ONE), F(ZERO), F(ONE),
                                            F(ZERO) };
    error = 0;
    masked_program = render_color_program_output(&masked, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("make the masked program", error);
    if (masked_program == NULL)
        test_exit();

    error = 0;
    words = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("make the surface memory", error);
    if (words == NULL)
        test_exit();

    const int rgba = sceGxmColorSurfaceInit(&surfaces[FORMAT_A8B8G8R8], SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                                            SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                            SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH, HEIGHT, STRIDE, (void *)words);
    PRINT("A8B8G8R8 color surface init", rgba);
    const int se = sceGxmColorSurfaceInit(&surfaces[FORMAT_SE5M9M9M9], SCE_GXM_COLOR_FORMAT_SE5M9M9M9_BGR,
                                          SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                          SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, WIDTH, HEIGHT, STRIDE, (void *)words);
    PRINT("SE5M9M9M9_BGR color surface init", se);
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("make the render target", created);
    if (rgba < 0 || se < 0 || created < 0)
        test_exit();

    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        run_case(&cases[i]);

    PRINT("destroy the render target", sceGxmDestroyRenderTarget(target));
    const SceUID block = sceKernelFindMemBlockByAddr((const void *)words, 0);
    PRINT("unmap the surface memory", sceGxmUnmapMemory((void *)words));
    PRINT("free the surface memory", block < 0 ? block : sceKernelFreeMemBlock(block));
    test_exit();
    return 0;
}
