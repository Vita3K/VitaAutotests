// The memory layout the GPU writes for color surfaces, linear and tiled. Each pixel (x, y) is drawn
// as two triangles covering (x, y) to (x + 1, y + 1) in its own color, 0xFF800000 | (y << 8) | x,
// so the word a color lands in shows where the GPU put that pixel. The block is filled with a marker
// before each scene and scanned after it, and the scan checks the words against four layout models:
// linear (y * stride + x), tiled with the surface width, and tiled with the stride rounded up or down
// to 32.
// The cases, all A8B8G8R8 with a 32 bit output register:
// - linear 64x64 with stride 64, as a control for the drawing
// - tiled 64x64 with stride 64
// - tiled 96x64 with stride 128
// - tiled 40x40 with stride 64
// - tiled 32x32 with stride 32
// - tiled 40x64 with stride 40, and 64x64 with stride 72
// Each case prints the results of its color surface init and render target create, the begin and
// end of its scene, then the counts of untouched, pixel colored and other words, the pixels each
// model puts in their words, the pixels whose color is in no word, the changed words past the
// surface size, and the first words matching no model. The surface size is stride * height for the
// linear case, and the stride rounded up to 32 times the height rounded up to 32 for a tiled one. A
// pixel drawn into more than one word shows as more words with a pixel color than pixels.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define KIB 0x400
#define BLOCK_BYTES (64 * KIB)
#define BLOCK_WORDS (BLOCK_BYTES / 4)
#define MARKER 0x5A5A5A5Au
#define PIXEL_HIGH 0xFF80u
#define BATCH_PIXELS 680
#define MAX_PIXELS (96 * 64)
#define MODELS 4

typedef struct surface_case {
    const char *name;
    SceGxmColorSurfaceType type;
    unsigned int width, height, stride;
} surface_case;

static const surface_case cases[] = {
    { "linear 64x64", SCE_GXM_COLOR_SURFACE_LINEAR, 64, 64, 64 },
    { "tiled 64x64", SCE_GXM_COLOR_SURFACE_TILED, 64, 64, 64 },
    { "tiled 96x64 stride 128", SCE_GXM_COLOR_SURFACE_TILED, 96, 64, 128 },
    { "tiled 40x40", SCE_GXM_COLOR_SURFACE_TILED, 40, 40, 64 },
    { "tiled 32x32", SCE_GXM_COLOR_SURFACE_TILED, 32, 32, 32 },
    { "tiled 40x64 stride 40", SCE_GXM_COLOR_SURFACE_TILED, 40, 64, 40 },
    { "tiled 64x64 stride 72", SCE_GXM_COLOR_SURFACE_TILED, 64, 64, 72 },
};

static const char *const model_names[MODELS] = { "linear", "tiled by width", "tiled by stride",
                                                   "tiled by stride rounded down" };

static void *block_base;
static volatile unsigned int *words;
static render_color_vertex verts[BATCH_PIXELS * 6];
static unsigned char seen[MAX_PIXELS];

static unsigned int pixel_color(unsigned int x, unsigned int y) {
    return 0xFF800000u | (y << 8) | x;
}

// Writes the two triangles of pixel (x, y) into v
static void set_pixel_quad(render_color_vertex *v, unsigned int x, unsigned int y) {
    const float x0 = (float)x, y0 = (float)y, x1 = x0 + 1.0f, y1 = y0 + 1.0f;
    const unsigned int color = pixel_color(x, y);
    const render_color_vertex quad[6] = {
        { x0, y0, 0.5f, color }, { x1, y0, 0.5f, color }, { x1, y1, 0.5f, color },
        { x0, y0, 0.5f, color }, { x1, y1, 0.5f, color }, { x0, y1, 0.5f, color },
    };
    for (int j = 0; j < 6; j++)
        v[j] = quad[j];
}

// Draws count pixels from first on, as one render_colored call
static void draw_batch(SceGxmFragmentProgram *program, unsigned int width, unsigned int first, unsigned int count) {
    for (unsigned int i = 0; i < count; i++) {
        const unsigned int pixel = first + i;
        set_pixel_quad(&verts[i * 6], pixel % width, pixel / width);
    }
    render_colored(program, SCE_GXM_PRIMITIVE_TRIANGLES, verts, (int)(count * 6));
}

// Draws every pixel of a width by height surface, in batches of BATCH_PIXELS
static void draw_pixels(SceGxmFragmentProgram *program, unsigned int width, unsigned int height) {
    const unsigned int total = width * height;
    for (unsigned int first = 0; first < total; first += BATCH_PIXELS) {
        const unsigned int left = total - first;
        draw_batch(program, width, first, left < BATCH_PIXELS ? left : BATCH_PIXELS);
    }
}

// Fills every word of the block with value, using 32 bit stores
static void fill_words(unsigned int value) {
    for (unsigned int i = 0; i < BLOCK_WORDS; i++)
        words[i] = value;
}

// Word index of pixel (x, y) in a linear surface
static unsigned int linear_index(unsigned int x, unsigned int y, unsigned int stride) {
    return y * stride + x;
}

// Word index of pixel (x, y) in a tiled surface of tiles_per_row tiles, each 32 by 32 pixels
static unsigned int tiled_index(unsigned int x, unsigned int y, unsigned int tiles_per_row) {
    const unsigned int tile = (y / 32) * tiles_per_row + x / 32;
    return tile * 1024 + (y % 32) * 32 + (x % 32);
}

// Word index of pixel (x, y) under layout model, 0 linear, 1 tiled by width, 2 tiled by stride, 3 tiled by
// stride rounded down
static unsigned int model_index(const surface_case *c, unsigned int model, unsigned int x, unsigned int y) {
    if (model == 0)
        return linear_index(x, y, c->stride);
    if (model == 1)
        return tiled_index(x, y, (c->width + 31) / 32);
    if (model == 2)
        return tiled_index(x, y, (c->stride + 31) / 32);
    return tiled_index(x, y, c->stride / 32);
}

// Scans the whole block after the scene and prints what the GPU wrote
static void scan_case(const surface_case *c) {
    const int linear = c->type == SCE_GXM_COLOR_SURFACE_LINEAR;
    const unsigned int first_model = linear ? 0 : 1;
    const unsigned int last_model = linear ? 0 : MODELS - 1;
    const unsigned int limit = linear ? c->stride * c->height
                                      : ((c->stride + 31) & ~31u) * ((c->height + 31) & ~31u);
    const unsigned int pixels = c->width * c->height;
    unsigned int untouched = 0, pixel_words = 0, other = 0, past = 0, unique = 0;
    unsigned int matches[MODELS] = { 0 };
    int bad_index[4] = { 0 }, bad_x[4] = { 0 }, bad_y[4] = { 0 };
    int bad_count = 0;

    for (unsigned int p = 0; p < pixels; p++)
        seen[p] = 0;
    for (unsigned int i = 0; i < BLOCK_WORDS; i++) {
        const unsigned int w = words[i];
        if (w == MARKER) {
            untouched++;
            continue;
        }
        if (i >= limit)
            past++;
        if ((w >> 16) != PIXEL_HIGH) {
            other++;
            continue;
        }
        pixel_words++;
        const unsigned int x = w & 0xFF, y = (w >> 8) & 0xFF;
        const int inside = x < c->width && y < c->height;
        int matched = 0;
        if (inside) {
            if (seen[y * c->width + x] == 0) {
                seen[y * c->width + x] = 1;
                unique++;
            }
            for (unsigned int m = first_model; m <= last_model; m++) {
                if (model_index(c, m, x, y) == i) {
                    matches[m]++;
                    matched = 1;
                }
            }
        }
        if (!matched && bad_count < 4) {
            bad_index[bad_count] = (int)i;
            bad_x[bad_count] = (int)x;
            bad_y[bad_count] = (int)y;
            bad_count++;
        }
    }

    PRINTF((int)untouched, "%s: words untouched", c->name);
    PRINTF((int)pixel_words, "%s: words with a pixel color", c->name);
    PRINTF((int)other, "%s: words not a pixel color or the marker", c->name);
    for (unsigned int m = first_model; m <= last_model; m++)
        PRINTF((int)matches[m], "%s: pixels where the %s model puts them", c->name, model_names[m]);
    PRINTF((int)(pixels - unique), "%s: pixels missing", c->name);
    PRINTF((int)past, "%s: changed words past the surface size", c->name);
    for (int k = 0; k < bad_count; k++)
        PRINTF(bad_index[k], "%s: word index of x %d y %d", c->name, bad_x[k], bad_y[k]);
}

// Runs one case: a target and a surface of its size, one scene that draws every pixel, then the scan
static void run_case(const surface_case *c, SceGxmFragmentProgram *program) {
    SceGxmColorSurface surface;
    SceGxmRenderTarget *target = NULL;
    fill_words(MARKER);
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_U8U8U8U8_ABGR, c->type,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                            c->width, c->height, c->stride, block_base);
    const int target_result = render_create_target(c->width, c->height, &target);
    PRINTF(init, "%s: color surface init", c->name);
    PRINTF(target_result, "%s: render target create", c->name);
    if (init < 0 || target_result < 0) {
        PRINTF(1, "%s: scene not drawn", c->name);
        return;
    }
    const int begin = render_begin_surface(target, NULL, &surface, NULL, c->width, c->height);
    PRINTF(begin, "%s: begin scene", c->name);
    if (begin >= 0)
        draw_pixels(program, c->width, c->height);
    PRINTF(render_end_surface(), "%s: render", c->name);
    scan_case(c);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    block_base = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("surface memory", error);
    if (block_base == NULL)
        test_exit();
    words = block_base;
    SceGxmFragmentProgram *program = render_color_program(NULL);
    if (program == NULL)
        test_exit();
    const unsigned int count = sizeof(cases) / sizeof(cases[0]);
    for (unsigned int i = 0; i < count; i++)
        run_case(&cases[i], program);
    test_exit();
    return 0;
}
