// Checks which tiles a scene writes on a 4x multisampled render target when a triangle covers a
// sample but no pixel centre, or a pixel centre but no sample, against the same triangles without
// multisampling. Without multisampling a scene writes no tile for a triangle with no pixel centre
// (render_touched_tile_rules), so this tells whether the 4x rule looks at the pixel centres or at
// the samples. It also shows how big the written area is in samples.
//
// The render targets are 64 by 64 pixels, one with 4x and one with no multisampling, each with a
// color program made with its multisample mode. The color surface is linear A8B8G8R8 with a 32 bit
// output register and SCE_GXM_COLOR_SURFACE_SCALE_NONE, so the 4x surface holds a pixel per sample,
// 128 by 128 with a stride of 128, and the other one 64 by 64. The depth stencil surface is a linear
// S8D24 surface with no stencil data, as wide as the color surface in samples, with force load
// disabled, force store enabled and a background depth of 1. Each surface is at the base of its own
// 256 KiB USER_RW_UNCACHE block. Before each scene the color block holds 0xFF808080 and the depth
// block 0x5A5A5A5A, so every depth word of a written tile changes. Positions are in pixels of the
// target. The 4x samples are s0 (3/8, 1/8), s1 (7/8, 3/8), s2 (1/8, 5/8) and s3 (5/8, 7/8) of a
// pixel (render_msaa_resolve).
//
// Each case runs one scene with no clear, depth test always and depth writes on, on each target:
// - "no draw": nothing drawn
// - "control": a green rectangle from (36, 36) to (44, 44) at depth 0.25
// - "centre, no sample": a green triangle (40.40, 40.42), (40.60, 40.42), (40.50, 40.60) at depth
//   0.25. It holds the centre (40.5, 40.5) of pixel (40, 40) and no 4x sample.
// - "one sample, no centre": a green triangle (40.775, 40.30), (40.975, 40.30), (40.875, 40.48). It
//   holds sample s1 (40.875, 40.375) of pixel (40, 40) and no pixel centre.
// - "no sample, no centre": a green triangle (40.66, 40.58), (40.74, 40.58), (40.70, 40.66). It holds
//   no sample and no pixel centre.
// Pixel (40, 40) is in tile (1, 1) of 32 by 32 pixels on the 1x surface, which is pixels (32, 32) to
// (63, 63). Its samples are surface pixels (80, 80) to (81, 81) on the 4x surface.
//
// Each case prints its begin scene and render results. Then the color words of pixel (40, 40): the
// 4 surface pixels of its samples, (80, 80), (81, 80), (80, 81) and (81, 81), on the 4x surface, and
// the one surface pixel on the other. Then the number of changed depth words in the surface and past
// it, the number of depth words holding the drawn depth, and a map of the depth surface in blocks of
// 8 by 8 words, a row of blocks a line: '.' for a block with no changed word, '#' for all changed,
// '+' for some.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define TARGET 64
#define BLOCK_BYTES (256 * 1024)
#define BLOCK_WORDS (BLOCK_BYTES / 4)
#define COLOR_FILL_WORD 0xFF808080u
#define DEPTH_FILL_WORD 0x5A5A5A5Au
#define GREEN 0xFF00FF00u
#define MAP_BLOCK 8

enum { MODE_1X, MODE_4X, MODE_COUNT };

static const SceGxmMultisampleMode modes[MODE_COUNT] = { SCE_GXM_MULTISAMPLE_NONE, SCE_GXM_MULTISAMPLE_4X };
static const char *const mode_names[MODE_COUNT] = { "1x", "4x" };
// The surfaces' width and height in samples
static const unsigned int sizes[MODE_COUNT] = { TARGET, 2 * TARGET };

enum shape { SHAPE_NONE, SHAPE_RECT, SHAPE_TRIANGLE };

typedef struct msaa_case {
    const char *name;
    enum shape shape;
    float x[3], y[3];
} msaa_case;

static const msaa_case cases[] = {
    { "no draw", SHAPE_NONE, { 0 }, { 0 } },
    { "control", SHAPE_RECT, { 36, 44 }, { 36, 44 } },
    { "centre, no sample", SHAPE_TRIANGLE, { 40.40f, 40.60f, 40.50f }, { 40.42f, 40.42f, 40.60f } },
    { "one sample, no centre", SHAPE_TRIANGLE, { 40.775f, 40.975f, 40.875f }, { 40.30f, 40.30f, 40.48f } },
    { "no sample, no centre", SHAPE_TRIANGLE, { 40.66f, 40.74f, 40.70f }, { 40.58f, 40.58f, 40.66f } },
};

static unsigned int *color_mem;
static unsigned int *depth_mem;
static SceGxmRenderTarget *targets[MODE_COUNT];
static SceGxmFragmentProgram *programs[MODE_COUNT];

static void fill_words(unsigned int *mem, int count, unsigned int value) {
    volatile unsigned int *words = mem;
    for (int i = 0; i < count; i++)
        words[i] = value;
}

static void setup(void) {
    int error = 0;
    color_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the color memory", error);
    depth_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the depth memory", error);
    if (color_mem == NULL || depth_mem == NULL)
        test_exit();
    for (int m = 0; m < MODE_COUNT; m++) {
        const int created = render_create_target_multisample(TARGET, TARGET, modes[m], &targets[m]);
        PRINTF(created, "%s: create the render target", mode_names[m]);
        error = 0;
        programs[m] = render_color_program_multisample(NULL, modes[m], &error);
        PRINTF(error, "%s: create the color program", mode_names[m]);
        if (created < 0 || programs[m] == NULL)
            test_exit();
    }
}

static int setup_surfaces(int mode, SceGxmColorSurface *color, SceGxmDepthStencilSurface *depth) {
    const unsigned int size = sizes[mode];
    const int c = sceGxmColorSurfaceInit(color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                         SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, size,
                                         size, size, color_mem);
    if (c < 0)
        return c;
    const int d = sceGxmDepthStencilSurfaceInit(depth, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                                SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, size, depth_mem, NULL);
    if (d < 0)
        return d;
    sceGxmDepthStencilSurfaceSetBackgroundDepth(depth, 1.0f);
    sceGxmDepthStencilSurfaceSetBackgroundStencil(depth, 0);
    sceGxmDepthStencilSurfaceSetForceLoadMode(depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    return 0;
}

static void print_line(const char *line, int len, int size) {
    test_output(line, len < size ? len : size - 1);
}

static void report(int mode, const char *name) {
    const unsigned int size = sizes[mode];
    const volatile unsigned int *color = color_mem;
    const volatile unsigned int *depth = depth_mem;
    if (mode == MODE_4X) {
        static const unsigned int at[4][2] = { { 80, 80 }, { 81, 80 }, { 80, 81 }, { 81, 81 } };
        for (int s = 0; s < 4; s++)
            PRINTF(color[at[s][1] * size + at[s][0]], "%s, %s: color of surface pixel (%u, %u)", name,
                   mode_names[mode], at[s][0], at[s][1]);
    } else {
        PRINTF(color[40 * size + 40], "%s, %s: color of surface pixel (40, 40)", name, mode_names[mode]);
    }
    int changed = 0, past = 0;
    unsigned int drawn_depth = 0;
    int drawn = 0;
    for (unsigned int i = 0; i < size * size; i++) {
        if (depth[i] == DEPTH_FILL_WORD)
            continue;
        changed++;
        // The drawn depth is the changed value that isn't the background depth 1
        if (depth[i] != 0x00FFFFFFu) {
            if (!drawn)
                drawn_depth = depth[i];
            drawn += depth[i] == drawn_depth;
        }
    }
    for (unsigned int i = size * size; i < BLOCK_WORDS; i++)
        past += depth[i] != DEPTH_FILL_WORD;
    PRINTF(changed, "%s, %s: changed depth words", name, mode_names[mode]);
    PRINTF(past, "%s, %s: changed depth words past the surface", name, mode_names[mode]);
    PRINTF(drawn_depth, "%s, %s: drawn depth value", name, mode_names[mode]);
    PRINTF(drawn, "%s, %s: words with the drawn depth", name, mode_names[mode]);
    for (unsigned int by = 0; by < size / MAP_BLOCK; by++) {
        char row[2 * TARGET / MAP_BLOCK + 1];
        for (unsigned int bx = 0; bx < size / MAP_BLOCK; bx++) {
            int n = 0;
            for (unsigned int y = by * MAP_BLOCK; y < (by + 1) * MAP_BLOCK; y++) {
                for (unsigned int x = bx * MAP_BLOCK; x < (bx + 1) * MAP_BLOCK; x++)
                    n += depth[y * size + x] != DEPTH_FILL_WORD;
            }
            row[bx] = n == 0 ? '.' : n == MAP_BLOCK * MAP_BLOCK ? '#' : '+';
        }
        row[size / MAP_BLOCK] = 0;
        char line[160];
        const int len =
            sceClibSnprintf(line, sizeof(line), "%s, %s: depth map row %2u: %s\n", name, mode_names[mode], by, row);
        print_line(line, len, sizeof(line));
    }
}

static void run_case(int mode, const msaa_case *c) {
    const char *name = c->name;
    fill_words(color_mem, BLOCK_WORDS, COLOR_FILL_WORD);
    fill_words(depth_mem, BLOCK_WORDS, DEPTH_FILL_WORD);
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    const int init = setup_surfaces(mode, &color, &depth);
    PRINTF(init, "%s, %s: set up the surfaces", name, mode_names[mode]);
    if (init < 0)
        return;
    const int begin = render_begin_surface(targets[mode], NULL, &color, &depth, TARGET, TARGET);
    if (begin >= 0) {
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        if (c->shape == SHAPE_RECT) {
            render_rect(programs[mode], c->x[0], c->y[0], c->x[1], c->y[1], 0.25f, GREEN);
        } else if (c->shape == SHAPE_TRIANGLE) {
            const render_color_vertex triangle[3] = { { c->x[0], c->y[0], 0.25f, GREEN },
                                                      { c->x[1], c->y[1], 0.25f, GREEN },
                                                      { c->x[2], c->y[2], 0.25f, GREEN } };
            render_colored(programs[mode], SCE_GXM_PRIMITIVE_TRIANGLES, triangle, 3);
        }
    }
    const int result = render_end_surface();
    PRINTF(begin, "%s, %s: begin scene", name, mode_names[mode]);
    PRINTF(result, "%s, %s: render", name, mode_names[mode]);
    if (begin < 0)
        return;
    report(mode, name);
}

int main(void) {
    const int init = render_init();
    PRINT("set up rendering", init);
    if (init < 0)
        test_exit();
    setup();
    for (int m = 0; m < MODE_COUNT; m++) {
        for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
            run_case(m, &cases[i]);
    }
    test_exit();
    return 0;
}
