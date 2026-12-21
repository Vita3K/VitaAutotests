// Checks which 32 by 32 tiles of a color surface the GPU writes back after a scene, and what counts as
// a draw touching a tile. The surfaces are SE5M9M9M9_BGR with a 64 bit output register and HALF4
// output, 4 bytes a pixel, all at the base of one 64 KiB USER_RW_UNCACHE block. Before each case every
// word of the block gets 0x80040201, a value the reload of a written back tile turns into 0x44020100.
// So a word still holding 0x80040201 was not written back, a word of 0x44020100 was reloaded and
// stored again, and a word of 0x7C060301 holds the gray 0xFF808080 a case draws. Any other value
// counts as other.
// The surfaces, each with a render target of its own size:
// - linear 40x40 with a stride of 64
// - linear 120x40 with a stride of 128
// - tiled 64x64 with a stride of 64
// - swizzled 64x64 with a stride of 64
// - linear 128x64 with a stride of 128
// The cases, each one scene with a gray rectangle at depth 0.5 unless said. Each scene sets the region
// clip to none right after it begins.
// - 1: linear 40x40, a rectangle from (34, 34) to (38, 38), inside tile (1, 1)
// - 2: linear 120x40, a rectangle from (100, 34) to (108, 38), inside tile (3, 1)
// - 3: tiled 64x64, a rectangle from (36, 4) to (44, 12), inside tile (1, 0)
// - 4: swizzled 64x64, the same rectangle, inside the square x 32 to 63, y 0 to 31
// - 5 control: linear 128x64, a rectangle from (4, 4) to (12, 12), inside tile (0, 0). The cases from
//   5a on use the same surface.
// - 5a: a triangle of zero area, its corners (4.5, 4.5), (8.5, 8.5) and (12.5, 12.5) on one line
// - 5b: a rectangle from (4.6, 4.6) to (4.9, 4.9), which holds no pixel centre
// - 5c: the control rectangle with clockwise culling, then with counter clockwise culling
// - 5d: the control rectangle with a region clip of outside (64, 0) to (127, 63), which draws only
//   inside that region, so not in tile (0, 0). The clip is set back to none after the draw.
// - 5e: the control rectangle at depth 2, then at depth -1
// - 5f: a rectangle from (200, 4) to (210, 12), outside the surface
// - 5g: the control rectangle with every channel masked out
// - 6 valid region to (63, 63): rectangles from (4, 4) to (12, 12) inside tile (0, 0) and from
//   (100, 36) to (108, 44) inside tile (3, 1)
// - 6 valid region to (47, 47): a rectangle from (36, 36) to (44, 44), inside tile (1, 1), which the
//   region only partly covers
// The test first prints the result of each setup call. Each case prints its begin scene and render
// results, then counts of words, all read after the scene ended. A case whose scene doesn't begin
// draws nothing. A case whose surface, render target or program wasn't made prints skipped instead,
// and without the color program or the memory the test stops after the setup lines. The first stride
// times 64 words of the block are split into regions of 1024 words. A linear surface splits them into
// its 32 by 32 tiles by pixel, each in two parts, the pixels inside the surface and the ones outside
// it (stride padding and rows from the height on), where a part with no words is not printed. A tiled
// or swizzled surface splits them by word index, 1024 words each. For
// each region it prints the rewritten and the drawn words, with the region size in the label, then
// the same for the words past the regions. Last it prints the count of other words in the block and,
// when there are any, the index and value of the first.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define BLOCK_BYTES (64 * 1024)
#define BLOCK_WORDS (BLOCK_BYTES / 4)
#define TILE 32
#define TILE_WORDS (TILE * TILE)
// Rows of a linear surface that the regions cover, two rows of tiles
#define AREA_ROWS 64
#define MAX_TILES 8
#define FILL_WORD 0x80040201u
#define REWRITTEN_WORD 0x44020100u
#define DRAWN_WORD 0x7C060301u
#define GRAY 0xFF808080u

#define F(name) SCE_GXM_BLEND_FACTOR_##name
#define FN(name) SCE_GXM_BLEND_FUNC_##name

struct surface_setup {
    const char *name;
    SceGxmColorSurfaceType type;
    unsigned int width, height, stride;
};

enum { SETUP_40, SETUP_120, SETUP_TILED, SETUP_SWIZZLED, SETUP_128, SETUP_COUNT };

static const struct surface_setup setups[SETUP_COUNT] = {
    { "linear 40x40", SCE_GXM_COLOR_SURFACE_LINEAR, 40, 40, 64 },
    { "linear 120x40", SCE_GXM_COLOR_SURFACE_LINEAR, 120, 40, 128 },
    { "tiled 64x64", SCE_GXM_COLOR_SURFACE_TILED, 64, 64, 64 },
    { "swizzled 64x64", SCE_GXM_COLOR_SURFACE_SWIZZLED, 64, 64, 64 },
    { "linear 128x64", SCE_GXM_COLOR_SURFACE_LINEAR, 128, 64, 128 },
};

enum draw_kind {
    DRAW_RECT,
    DRAW_ZERO_AREA,
    DRAW_CULL_CW,
    DRAW_CULL_CCW,
    DRAW_REGION_CLIP,
    DRAW_MASKED,
    // The rectangle of the case and one from (100, 36) to (108, 44)
    DRAW_TWO_RECTS,
};

static const SceGxmValidRegion region_63 = { .xMax = 63, .yMax = 63 };
static const SceGxmValidRegion region_47 = { .xMax = 47, .yMax = 47 };

struct touch_case {
    const char *name;
    int setup;
    enum draw_kind kind;
    float x0, y0, x1, y1, z;
    const SceGxmValidRegion *region;
};

static const struct touch_case cases[] = {
    { "1 linear 40x40", SETUP_40, DRAW_RECT, 34, 34, 38, 38, 0.5f, NULL },
    { "2 linear 120x40", SETUP_120, DRAW_RECT, 100, 34, 108, 38, 0.5f, NULL },
    { "3 tiled 64x64", SETUP_TILED, DRAW_RECT, 36, 4, 44, 12, 0.5f, NULL },
    { "4 swizzled 64x64", SETUP_SWIZZLED, DRAW_RECT, 36, 4, 44, 12, 0.5f, NULL },
    { "5 control", SETUP_128, DRAW_RECT, 4, 4, 12, 12, 0.5f, NULL },
    { "5a zero area", SETUP_128, DRAW_ZERO_AREA, 0, 0, 0, 0, 0.5f, NULL },
    { "5b no pixel centre", SETUP_128, DRAW_RECT, 4.6f, 4.6f, 4.9f, 4.9f, 0.5f, NULL },
    { "5c cull clockwise", SETUP_128, DRAW_CULL_CW, 4, 4, 12, 12, 0.5f, NULL },
    { "5c cull counter clockwise", SETUP_128, DRAW_CULL_CCW, 4, 4, 12, 12, 0.5f, NULL },
    { "5d region clip", SETUP_128, DRAW_REGION_CLIP, 4, 4, 12, 12, 0.5f, NULL },
    { "5e depth 2", SETUP_128, DRAW_RECT, 4, 4, 12, 12, 2.0f, NULL },
    { "5e depth -1", SETUP_128, DRAW_RECT, 4, 4, 12, 12, -1.0f, NULL },
    { "5f outside the surface", SETUP_128, DRAW_RECT, 200, 4, 210, 12, 0.5f, NULL },
    { "5g masked", SETUP_128, DRAW_MASKED, 4, 4, 12, 12, 0.5f, NULL },
    { "6 valid region to (63, 63)", SETUP_128, DRAW_TWO_RECTS, 4, 4, 12, 12, 0.5f, &region_63 },
    { "6 valid region to (47, 47)", SETUP_128, DRAW_RECT, 36, 36, 44, 44, 0.5f, &region_47 },
};

// Word counts of one case. Index 0 of the second dimension is inside the surface, 1 outside it.
struct counts {
    int total[MAX_TILES][2];
    int rewritten[MAX_TILES][2];
    int drawn[MAX_TILES][2];
    int past_total, past_rewritten, past_drawn;
    int other;
    unsigned int first_other_index, first_other;
};

static SceGxmColorSurface surfaces[SETUP_COUNT];
static SceGxmRenderTarget *targets[SETUP_COUNT];
// Whether the surface and the render target of a setup were made
static int ready[SETUP_COUNT];
static volatile unsigned int *words;
static SceGxmFragmentProgram *draw_program, *masked_program;
static struct counts counts;

static void fill(void) {
    for (unsigned int i = 0; i < BLOCK_WORDS; i++)
        words[i] = FILL_WORD;
}

// Counts every word of the block by its value and region, for the layout of s
static void count_words(const struct surface_setup *s) {
    sceClibMemset(&counts, 0, sizeof(counts));
    const unsigned int area = s->stride * AREA_ROWS;
    for (unsigned int i = 0; i < BLOCK_WORDS; i++) {
        const unsigned int word = words[i];
        const int rewritten = word == REWRITTEN_WORD;
        const int drawn = word == DRAWN_WORD;
        if (word != FILL_WORD && !rewritten && !drawn) {
            if (counts.other == 0) {
                counts.first_other_index = i;
                counts.first_other = word;
            }
            counts.other++;
        }
        if (i >= area) {
            counts.past_total++;
            counts.past_rewritten += rewritten;
            counts.past_drawn += drawn;
            continue;
        }
        unsigned int tile = i / TILE_WORDS;
        int outside = 0;
        if (s->type == SCE_GXM_COLOR_SURFACE_LINEAR) {
            const unsigned int x = i % s->stride;
            const unsigned int y = i / s->stride;
            tile = (y / TILE) * (s->stride / TILE) + x / TILE;
            outside = x >= s->width || y >= s->height;
        }
        counts.total[tile][outside]++;
        counts.rewritten[tile][outside] += rewritten;
        counts.drawn[tile][outside] += drawn;
    }
}

static void print_counts(const char *name, const struct surface_setup *s) {
    const unsigned int tiles = s->stride * AREA_ROWS / TILE_WORDS;
    const unsigned int tiles_x = s->stride / TILE;
    for (unsigned int t = 0; t < tiles; t++) {
        for (int outside = 0; outside < 2; outside++) {
            const int total = counts.total[t][outside];
            if (total == 0)
                continue;
            if (s->type == SCE_GXM_COLOR_SURFACE_LINEAR) {
                const char *part = outside ? "outside" : "in";
                PRINTF(counts.rewritten[t][outside], "%s: tile (%u, %u) %s the surface, rewritten of %d", name,
                       t % tiles_x, t / tiles_x, part, total);
                PRINTF(counts.drawn[t][outside], "%s: tile (%u, %u) %s the surface, drawn of %d", name, t % tiles_x,
                       t / tiles_x, part, total);
            } else {
                PRINTF(counts.rewritten[t][0], "%s: words %u to %u, rewritten of %d", name, t * TILE_WORDS,
                       t * TILE_WORDS + TILE_WORDS - 1, total);
                PRINTF(counts.drawn[t][0], "%s: words %u to %u, drawn of %d", name, t * TILE_WORDS,
                       t * TILE_WORDS + TILE_WORDS - 1, total);
            }
        }
    }
    PRINTF(counts.past_rewritten, "%s: past the regions, rewritten of %d", name, counts.past_total);
    PRINTF(counts.past_drawn, "%s: past the regions, drawn of %d", name, counts.past_total);
    PRINTF(counts.other, "%s: other words in the block", name);
    if (counts.other > 0) {
        PRINTF(counts.first_other_index, "%s: first other word index", name);
        PRINTF(counts.first_other, "%s: first other word", name);
    }
}

static void draw_case(const struct touch_case *c) {
    switch (c->kind) {
    case DRAW_RECT:
        render_rect(draw_program, c->x0, c->y0, c->x1, c->y1, c->z, GRAY);
        break;
    case DRAW_ZERO_AREA: {
        const render_color_vertex line[3] = {
            { 4.5f, 4.5f, 0.5f, GRAY },
            { 8.5f, 8.5f, 0.5f, GRAY },
            { 12.5f, 12.5f, 0.5f, GRAY },
        };
        render_colored(draw_program, SCE_GXM_PRIMITIVE_TRIANGLES, line, 3);
        break;
    }
    case DRAW_CULL_CW:
    case DRAW_CULL_CCW:
        sceGxmSetCullMode(render_context, c->kind == DRAW_CULL_CW ? SCE_GXM_CULL_CW : SCE_GXM_CULL_CCW);
        render_rect(draw_program, c->x0, c->y0, c->x1, c->y1, c->z, GRAY);
        sceGxmSetCullMode(render_context, SCE_GXM_CULL_NONE);
        break;
    case DRAW_REGION_CLIP:
        sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_OUTSIDE, 64, 0, 127, 63);
        render_rect(draw_program, c->x0, c->y0, c->x1, c->y1, c->z, GRAY);
        sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_NONE, 0, 0, 0, 0);
        break;
    case DRAW_MASKED:
        render_rect(masked_program, c->x0, c->y0, c->x1, c->y1, c->z, GRAY);
        break;
    case DRAW_TWO_RECTS:
        render_rect(draw_program, c->x0, c->y0, c->x1, c->y1, c->z, GRAY);
        render_rect(draw_program, 100, 36, 108, 44, c->z, GRAY);
        break;
    }
}

static void run_case(const struct touch_case *c) {
    const struct surface_setup *s = &setups[c->setup];
    if (!ready[c->setup] || (c->kind == DRAW_MASKED && masked_program == NULL)) {
        PRINTF(1, "%s: skipped", c->name);
        return;
    }
    fill();
    const int begin =
        render_begin_surface(targets[c->setup], c->region, &surfaces[c->setup], NULL, s->width, s->height);
    if (begin >= 0) {
        sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_NONE, 0, 0, 0, 0);
        draw_case(c);
    }
    const int result = render_end_surface();
    count_words(s);
    PRINTF(begin, "%s: begin scene", c->name);
    PRINTF(result, "%s: render", c->name);
    print_counts(c->name, s);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    draw_program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("make the color program", error);
    static const SceGxmBlendInfo masked = { SCE_GXM_COLOR_MASK_NONE, FN(NONE), FN(NONE), F(ONE), F(ZERO), F(ONE),
                                            F(ZERO) };
    error = 0;
    masked_program = render_color_program_output(&masked, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("make the masked program", error);
    if (draw_program == NULL)
        test_exit();

    error = 0;
    words = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("make the surface memory", error);
    if (words == NULL)
        test_exit();

    for (int i = 0; i < SETUP_COUNT; i++) {
        const struct surface_setup *s = &setups[i];
        const int init = sceGxmColorSurfaceInit(&surfaces[i], SCE_GXM_COLOR_FORMAT_SE5M9M9M9_BGR, s->type,
                                                SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT,
                                                s->width, s->height, s->stride, (void *)words);
        PRINTF(init, "%s: color surface init", s->name);
        const int created = render_create_target(s->width, s->height, &targets[i]);
        PRINTF(created, "%s: make the render target", s->name);
        ready[i] = init >= 0 && created >= 0;
    }

    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        run_case(&cases[i]);

    test_exit();
    return 0;
}
