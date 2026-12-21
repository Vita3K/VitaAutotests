// What the GPU writes to a color surface with SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE, and with
// SCE_GXM_COLOR_SURFACE_SCALE_NONE, on render targets of 64 by 64 pixels with 4x, 2x and no
// multisampling. Each surface is linear A8B8G8R8 with a 32 bit output register and a stride of twice
// its width, at the base of a 256 KiB USER_RW_UNCACHE block, so writes into the stride padding and
// past the surface show. Each target has a color program made with its multisample mode. The cases,
// as target, scale mode and surface size:
// - 4x downscale 64x64 and 4x downscale 32x32, a surface of the target size and of half of it
// - 4x none 64x64 and 4x none 128x128, the target size and twice it
// - 2x downscale 64x64 and 2x downscale 32x32
// - 2x none 64x128, two surface rows for each pixel row of the target
// - 1x downscale 32x32, half the size of a target without multisampling
// Each case has two scenes. Before each one the whole block holds a pattern of one unique word per
// index, 0xA5000000 plus the index. Positions are in pixels of the target.
// - full: a black 0xFF000000 rectangle over the whole target, then red 0xFF0000FF draws. Nine
//   rectangles from (16, 2k) to (20 + k/8, 2k + 2) for k from 0 to 8 put a right edge at k eighths
//   of pixel (20, 2k). Nine rectangles from (32 + 2k, 16) to (34 + 2k, 20 + k/8) put a bottom edge
//   at k eighths of pixel (32 + 2k, 20). A triangle (24, 40), (48, 40), (24, 64) has its long edge
//   through the centers of pixels (43, 44) and (44, 43).
// - partial: a red rectangle from (4, 4) to (12, 12) over the pattern, for the reload
// For each case it prints the init result of the surface, then for each scene the begin result and,
// when the scene began, its end result. A case whose init or full scene begin fails stops there.
// After the full scene: how many pixels of the surface are black, red, still the pattern, and
// anything else, how many words of the stride padding and past the surface (stride times height
// words) changed, and the index past the last changed word of the block. Then the value of each
// probed pixel of the target: the word of the surface pixel holding it when it is one, or the red
// bytes of the surface pixels it spans, row by row from the low byte, when it spans several.
// After the partial scene: how many surface pixels under the rectangle are red, how many outside it
// changed, the changed words of the padding and past the surface, the first 4 changed pixels outside
// the rectangle with their pattern in the label, and a map of 8 by 8 pixel blocks of the surface: P
// for a block that kept the pattern, D for all red, X for all changed to something else, + for mixed.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define TARGET 64
#define BLOCK_BYTES (256 * 1024)
#define BLOCK_WORDS (BLOCK_BYTES / 4)
// The most pixels a surface has
#define MAX_PIXELS (128 * 128)
#define MAX_WIDTH 128
#define BLACK 0xFF000000u
#define RED 0xFF0000FFu
#define MAP_BLOCK 8
// The most changed pixels the partial scene prints
#define MAX_REPORTED 4

enum { MODE_1X, MODE_2X, MODE_4X, MODE_COUNT };

static const SceGxmMultisampleMode modes[MODE_COUNT] = { SCE_GXM_MULTISAMPLE_NONE, SCE_GXM_MULTISAMPLE_2X,
                                                         SCE_GXM_MULTISAMPLE_4X };
static const char *const mode_names[MODE_COUNT] = { "1x", "2x", "4x" };

typedef struct surface_case {
    const char *name;
    int mode;
    SceGxmColorSurfaceScaleMode scale;
    unsigned int width, height;
} surface_case;

#define DOWNSCALE SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE
#define NONE SCE_GXM_COLOR_SURFACE_SCALE_NONE

static const surface_case cases[] = {
    { "4x downscale 64x64", MODE_4X, DOWNSCALE, 64, 64 }, { "4x downscale 32x32", MODE_4X, DOWNSCALE, 32, 32 },
    { "4x none 64x64", MODE_4X, NONE, 64, 64 },           { "4x none 128x128", MODE_4X, NONE, 128, 128 },
    { "2x downscale 64x64", MODE_2X, DOWNSCALE, 64, 64 }, { "2x downscale 32x32", MODE_2X, DOWNSCALE, 32, 32 },
    { "2x none 64x128", MODE_2X, NONE, 64, 128 },         { "1x downscale 32x32", MODE_1X, DOWNSCALE, 32, 32 },
};

// The pixels on and next to the long edge of the triangle, and where they are
static const int diagonal[4][2] = { { 43, 44 }, { 44, 43 }, { 43, 43 }, { 44, 44 } };
static const char *const diagonal_names[4] = { "on the edge", "on the edge", "inside", "outside" };

static void *block;
static volatile unsigned int *words;
static SceGxmRenderTarget *targets[MODE_COUNT];
static SceGxmFragmentProgram *programs[MODE_COUNT];
// The class of each surface pixel after the partial scene, row by row
static char classes[MAX_PIXELS];

static unsigned int pattern(unsigned int i) {
    return 0xA5000000u | i;
}

static void fill_pattern(void) {
    for (unsigned int i = 0; i < BLOCK_WORDS; i++)
        words[i] = pattern(i);
}

static unsigned int stride_of(const surface_case *c) {
    return 2 * c->width;
}

static unsigned int surface_word(const surface_case *c, unsigned int x, unsigned int y) {
    return words[y * stride_of(c) + x];
}

// The value of target pixel (x, y), as the header says
static unsigned int probe(const surface_case *c, unsigned int x, unsigned int y) {
    const unsigned int x0 = x * c->width / TARGET, y0 = y * c->height / TARGET;
    unsigned int x1 = (x + 1) * c->width / TARGET, y1 = (y + 1) * c->height / TARGET;
    if (x1 <= x0)
        x1 = x0 + 1;
    if (y1 <= y0)
        y1 = y0 + 1;
    if (x1 - x0 == 1 && y1 - y0 == 1)
        return surface_word(c, x0, y0);
    unsigned int value = 0, shift = 0;
    for (unsigned int sy = y0; sy < y1; sy++) {
        for (unsigned int sx = x0; sx < x1 && shift < 32; sx++) {
            value |= (surface_word(c, sx, sy) & 0xFF) << shift;
            shift += 8;
        }
    }
    return value;
}

// Whether surface pixel (x, y) is in the target pixels under the partial rectangle
static int under_rect(const surface_case *c, unsigned int x, unsigned int y) {
    const unsigned int tx = x * TARGET / c->width, ty = y * TARGET / c->height;
    return tx >= 4 && tx < 12 && ty >= 4 && ty < 12;
}

// Counts the changed words in the stride padding, and past the surface
static void count_outside(const surface_case *c, int *padding, int *past) {
    const unsigned int stride = stride_of(c);
    *padding = 0;
    *past = 0;
    for (unsigned int y = 0; y < c->height; y++) {
        for (unsigned int x = c->width; x < stride; x++) {
            const unsigned int i = y * stride + x;
            *padding += words[i] != pattern(i);
        }
    }
    for (unsigned int i = stride * c->height; i < BLOCK_WORDS; i++)
        *past += words[i] != pattern(i);
}

// Starts a scene on the target of the case and returns the result. When the scene didn't begin, it
// prints the result and ends the scene anyway, which clears the error for the next scene.
static int begin_scene(const surface_case *c, const char *scene, const SceGxmColorSurface *surface) {
    const int begin = render_begin_surface(targets[c->mode], NULL, surface, NULL, TARGET, TARGET);
    if (begin < 0) {
        render_end_surface();
        PRINTF(begin, "%s %s: begin", c->name, scene);
    }
    return begin;
}

// Returns whether the full scene began
static int full_scene(const surface_case *c, const SceGxmColorSurface *surface) {
    SceGxmFragmentProgram *program = programs[c->mode];
    fill_pattern();
    const int begin = begin_scene(c, "full", surface);
    if (begin < 0)
        return 0;
    render_rect(program, 0, 0, TARGET, TARGET, 0.5f, BLACK);
    for (int k = 0; k <= 8; k++) {
        render_rect(program, 16, 2 * k, 20 + k / 8.0f, 2 * k + 2, 0.5f, RED);
        render_rect(program, 32 + 2 * k, 16, 34 + 2 * k, 20 + k / 8.0f, 0.5f, RED);
    }
    const render_color_vertex triangle[3] = {
        { 24, 40, 0.5f, RED },
        { 48, 40, 0.5f, RED },
        { 24, 64, 0.5f, RED },
    };
    render_colored(program, SCE_GXM_PRIMITIVE_TRIANGLES, triangle, 3);
    const int end = render_end_surface();

    int black = 0, red = 0, kept = 0, other = 0, padding, past;
    for (unsigned int y = 0; y < c->height; y++) {
        for (unsigned int x = 0; x < c->width; x++) {
            const unsigned int i = y * stride_of(c) + x;
            const unsigned int word = words[i];
            if (word == BLACK)
                black++;
            else if (word == RED)
                red++;
            else if (word == pattern(i))
                kept++;
            else
                other++;
        }
    }
    count_outside(c, &padding, &past);
    unsigned int last = 0;
    for (unsigned int i = 0; i < BLOCK_WORDS; i++) {
        if (words[i] != pattern(i))
            last = i + 1;
    }
    unsigned int right[9], bottom[9], diag[4];
    for (int k = 0; k <= 8; k++) {
        right[k] = probe(c, 20, 2 * k);
        bottom[k] = probe(c, 32 + 2 * k, 20);
    }
    for (int d = 0; d < 4; d++)
        diag[d] = probe(c, diagonal[d][0], diagonal[d][1]);

    PRINTF(begin, "%s full: begin", c->name);
    PRINTF(end, "%s full: end", c->name);
    PRINTF(black, "%s full: black pixels", c->name);
    PRINTF(red, "%s full: red pixels", c->name);
    PRINTF(kept, "%s full: pixels with the pattern", c->name);
    PRINTF(other, "%s full: other pixels", c->name);
    PRINTF(padding, "%s full: changed words in the stride padding", c->name);
    PRINTF(past, "%s full: changed words past the surface", c->name);
    PRINTF(last, "%s full: index past the last changed word", c->name);
    for (int k = 0; k <= 8; k++)
        PRINTF(right[k], "%s full: pixel (20, %d), right edge at %d/8", c->name, 2 * k, k);
    for (int k = 0; k <= 8; k++)
        PRINTF(bottom[k], "%s full: pixel (%d, 20), bottom edge at %d/8", c->name, 32 + 2 * k, k);
    for (int d = 0; d < 4; d++)
        PRINTF(diag[d], "%s full: pixel (%d, %d), %s of the triangle", c->name, diagonal[d][0], diagonal[d][1],
               diagonal_names[d]);
    return 1;
}

// The class of an 8 by 8 block of the surface, or '+' when its pixels differ
static char block_class(const surface_case *c, unsigned int bx, unsigned int by) {
    const char first = classes[by * MAP_BLOCK * c->width + bx * MAP_BLOCK];
    for (unsigned int y = by * MAP_BLOCK; y < (by + 1) * MAP_BLOCK; y++) {
        for (unsigned int x = bx * MAP_BLOCK; x < (bx + 1) * MAP_BLOCK; x++) {
            if (classes[y * c->width + x] != first)
                return '+';
        }
    }
    return first;
}

static void partial_scene(const surface_case *c, const SceGxmColorSurface *surface) {
    fill_pattern();
    const int begin = begin_scene(c, "partial", surface);
    if (begin < 0)
        return;
    render_rect(programs[c->mode], 4, 4, 12, 12, 0.5f, RED);
    const int end = render_end_surface();

    int red_under = 0, total_under = 0, changed_outside = 0, total_outside = 0, padding, past;
    int reported = 0;
    unsigned int reported_x[MAX_REPORTED], reported_y[MAX_REPORTED];
    unsigned int reported_was[MAX_REPORTED], reported_now[MAX_REPORTED];
    for (unsigned int y = 0; y < c->height; y++) {
        for (unsigned int x = 0; x < c->width; x++) {
            const unsigned int i = y * stride_of(c) + x;
            const unsigned int word = words[i];
            classes[y * c->width + x] = word == pattern(i) ? 'P' : word == RED ? 'D' : 'X';
            if (under_rect(c, x, y)) {
                total_under++;
                red_under += word == RED;
                continue;
            }
            total_outside++;
            if (word == pattern(i))
                continue;
            changed_outside++;
            if (reported < MAX_REPORTED) {
                reported_x[reported] = x;
                reported_y[reported] = y;
                reported_was[reported] = pattern(i);
                reported_now[reported] = word;
                reported++;
            }
        }
    }
    count_outside(c, &padding, &past);

    PRINTF(begin, "%s partial: begin", c->name);
    PRINTF(end, "%s partial: end", c->name);
    PRINTF(red_under, "%s partial: red pixels under the rectangle, of %d", c->name, total_under);
    PRINTF(changed_outside, "%s partial: changed pixels outside the rectangle, of %d", c->name, total_outside);
    PRINTF(padding, "%s partial: changed words in the stride padding", c->name);
    PRINTF(past, "%s partial: changed words past the surface", c->name);
    for (int r = 0; r < reported; r++)
        PRINTF(reported_now[r], "%s partial: (%u, %u) was %08X", c->name, reported_x[r], reported_y[r],
               reported_was[r]);
    for (unsigned int by = 0; by < c->height / MAP_BLOCK; by++) {
        char cells[MAX_WIDTH / MAP_BLOCK + 1];
        char line[96];
        for (unsigned int bx = 0; bx < c->width / MAP_BLOCK; bx++)
            cells[bx] = block_class(c, bx, by);
        cells[c->width / MAP_BLOCK] = '\0';
        const int len = sceClibSnprintf(line, sizeof(line), "%s partial map row %u: %s\n", c->name, by, cells);
        test_output(line, len < (int)sizeof(line) ? len : (int)sizeof(line) - 1);
    }
}

static void run_case(const surface_case *c) {
    if (targets[c->mode] == NULL || programs[c->mode] == NULL)
        return;
    SceGxmColorSurface surface;
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            c->scale, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, c->width, c->height,
                                            stride_of(c), block);
    PRINTF(init, "%s: init", c->name);
    if (init < 0)
        return;
    if (full_scene(c, &surface))
        partial_scene(c, &surface);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    block = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the surface memory", error);
    if (block == NULL)
        test_exit();
    words = block;

    for (int m = 0; m < MODE_COUNT; m++) {
        const int created = render_create_target_multisample(TARGET, TARGET, modes[m], &targets[m]);
        PRINTF(created, "%s: create the render target", mode_names[m]);
        if (created < 0)
            targets[m] = NULL;
        programs[m] = render_color_program_multisample(NULL, modes[m], &error);
        PRINTF(error, "%s: make the color program", mode_names[m]);
        if (error < 0)
            programs[m] = NULL;
    }

    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        run_case(&cases[i]);

    test_exit();
    return 0;
}
