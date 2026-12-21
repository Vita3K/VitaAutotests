// How the GPU combines the samples of a pixel when a scene stores a multisampled render target to a
// surface with SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE: whether it is one average of all samples
// rounded down, or two averages of sample pairs rounded down and then their average rounded down,
// and which samples pair up. It also shows where SCE_GXM_COLOR_SURFACE_SCALE_NONE stores each sample.
// The render targets are 64 by 64 pixels with 4x, 2x and no multisampling, and each has a color
// program made with its multisample mode. Every surface is linear A8B8G8R8 with a 32 bit output
// register and a stride of its width, at the base of one 64 KiB USER_RW_UNCACHE block. Before each
// scene every word of the block holds 0xFF808080. Positions are in pixels of the target.
// A sample is set by a rectangle a quarter pixel on each side around it, which covers no other
// sample. The 4x samples are s0 (3/8, 1/8), s1 (7/8, 3/8), s2 (1/8, 5/8) and s3 (5/8, 7/8) of the
// pixel, the 2x ones s0 (1/4, 1/4) and s1 (3/4, 3/4).
// The cases:
// - 4x none, a surface of 128 by 128: pixel (2, 2) gets red 0x10 on s0, 0x20 on s1, 0x30 on s2 and
//   0x40 on s3. It prints the 2 by 2 surface pixels of that target pixel. Every sample is drawn,
//   since a sample no draw covers in a pixel that a draw covers in part doesn't always keep the
//   reloaded value.
// - 4x downscale, a surface of 64 by 64: 12 pixels, (4 + 2p, 4) for placement p, get one rectangle
//   on each sample. Red takes 0x41 on two samples and 0x40 and 0x42 on the other two, green 0xA1,
//   0xA0 and 0xA2 the same way, blue is 0x80 and alpha 0xFF on all four. One average rounded down
//   gives 0x41 and 0xA1 for every placement. Pair averages give 0x41 and 0xA1 only when the two 0x41
//   samples are a pair, and 0x40 and 0xA0 otherwise. Placements 0 to 5 put 0x41 on the samples
//   (0, 1), (0, 2), (0, 3), (1, 2), (1, 3) and (2, 3), with 0x40 on the lower other sample and 0x42
//   on the higher one. Placements 6 to 11 are the same with 0x40 and 0x42 swapped. It prints the
//   word of each pixel, and then 4 pixels with all samples set the same, to 0x41, 0x40, 0x42 and 0x00
//   in red and green, as a check.
// - 2x downscale, a surface of 64 by 64: pixels (4, 8) and (6, 8) get red 0x41 and green 0xA1 on one
//   sample and red 0x40 and green 0xA0 on the other, s0 first and then s1 first. One average rounded
//   down gives 0x40 and 0xA0.
// - 1x downscale, a surface of 32 by 32: the 2 by 2 target pixels of surface pixel (2 + p, 2) for
//   placement p are drawn like the 4x samples, s0 the top left pixel, s1 the top right, s2 the
//   bottom left and s3 the bottom right.
// Each case prints its init result, its begin and end results, and then its pixels.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define TARGET 64
#define BLOCK_BYTES (64 * 1024)
#define BLOCK_WORDS (BLOCK_BYTES / 4)
#define BACKGROUND 0xFF808080u
#define PLACEMENTS 12

enum { MODE_1X, MODE_2X, MODE_4X, MODE_COUNT };

static const SceGxmMultisampleMode modes[MODE_COUNT] = { SCE_GXM_MULTISAMPLE_NONE, SCE_GXM_MULTISAMPLE_2X,
                                                         SCE_GXM_MULTISAMPLE_4X };
static const char *const mode_names[MODE_COUNT] = { "1x", "2x", "4x" };

// The 4x sample positions in eighths of a pixel
static const int sample_4x[4][2] = { { 3, 1 }, { 7, 3 }, { 1, 5 }, { 5, 7 } };
// The 2x sample positions in eighths of a pixel
static const int sample_2x[2][2] = { { 2, 2 }, { 6, 6 } };

// The color each sample of the 4x none case takes
static const unsigned int sample_colors[4] = { 0xFF000010u, 0xFF000020u, 0xFF000030u, 0xFF000040u };

// The two samples that take 0x41 in each of placements 0 to 5
static const int pairs[6][2] = { { 0, 1 }, { 0, 2 }, { 0, 3 }, { 1, 2 }, { 1, 3 }, { 2, 3 } };

static void *block;
static volatile unsigned int *words;
static SceGxmRenderTarget *targets[MODE_COUNT];
static SceGxmFragmentProgram *programs[MODE_COUNT];

static void fill_background(void) {
    for (unsigned int i = 0; i < BLOCK_WORDS; i++)
        words[i] = BACKGROUND;
}

static unsigned int color_of(unsigned int red, unsigned int green) {
    return 0xFF800000u | (green << 8) | red;
}

// Draws the rectangle a quarter pixel on each side around the point (x, y) in eighths of a pixel
static void sample_rect(SceGxmFragmentProgram *program, int x, int y, unsigned int color) {
    render_rect(program, (x - 1) / 8.0f, (y - 1) / 8.0f, (x + 1) / 8.0f, (y + 1) / 8.0f, 0.5f, color);
}

// The red step of each sample in placement p: 1 for 0x41, 0 for 0x40 and 2 for 0x42
static void placement_steps(int p, int steps[4]) {
    const int *pair = pairs[p % 6];
    int others = 0;
    for (int s = 0; s < 4; s++) {
        if (s == pair[0] || s == pair[1]) {
            steps[s] = 1;
        } else {
            const int low = p < 6 ? others == 0 : others == 1;
            steps[s] = low ? 0 : 2;
            others++;
        }
    }
}

static int init_surface(SceGxmColorSurface *surface, const char *name, SceGxmColorSurfaceScaleMode scale,
                        unsigned int size) {
    const int init = sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            scale, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, size, size, size, block);
    PRINTF(init, "%s: init", name);
    return init;
}

// Starts a scene on the target of mode and prints the result. When the scene didn't begin, it ends
// the scene anyway, which clears the error for the next scene, and returns 0.
static int begin_scene(int mode, const char *name, const SceGxmColorSurface *surface) {
    fill_background();
    const int begin = render_begin_surface(targets[mode], NULL, surface, NULL, TARGET, TARGET);
    PRINTF(begin, "%s: begin", name);
    if (begin < 0) {
        render_end_surface();
        return 0;
    }
    return 1;
}

static void end_scene(const char *name) {
    PRINTF(render_end_surface(), "%s: end", name);
}

static void case_4x_none(void) {
    const char *name = "4x none";
    SceGxmColorSurface surface;
    if (init_surface(&surface, name, SCE_GXM_COLOR_SURFACE_SCALE_NONE, 2 * TARGET) < 0)
        return;
    if (!begin_scene(MODE_4X, name, &surface))
        return;
    for (int s = 0; s < 4; s++)
        sample_rect(programs[MODE_4X], 8 * 2 + sample_4x[s][0], 8 * 2 + sample_4x[s][1], sample_colors[s]);
    end_scene(name);
    const unsigned int stride = 2 * TARGET;
    for (unsigned int j = 0; j < 2; j++) {
        for (unsigned int i = 0; i < 2; i++)
            PRINTF(words[(4 + j) * stride + 4 + i], "4x none: pixel (2, 2), surface pixel (%u, %u)", i, j);
    }
}

static void case_4x_downscale(void) {
    const char *name = "4x downscale";
    SceGxmColorSurface surface;
    if (init_surface(&surface, name, SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE, TARGET) < 0)
        return;
    if (!begin_scene(MODE_4X, name, &surface))
        return;
    for (int p = 0; p < PLACEMENTS; p++) {
        int steps[4];
        placement_steps(p, steps);
        for (int s = 0; s < 4; s++)
            sample_rect(programs[MODE_4X], 8 * (4 + 2 * p) + sample_4x[s][0], 8 * 4 + sample_4x[s][1],
                        color_of(0x40 + steps[s], 0xA0 + steps[s]));
    }
    static const unsigned int same[4] = { 0x41, 0x40, 0x42, 0x00 };
    for (int c = 0; c < 4; c++) {
        for (int s = 0; s < 4; s++)
            sample_rect(programs[MODE_4X], 8 * (4 + 2 * c) + sample_4x[s][0], 8 * 6 + sample_4x[s][1],
                        color_of(same[c], same[c] ? same[c] + 0x60 : 0));
    }
    end_scene(name);
    for (int p = 0; p < PLACEMENTS; p++) {
        int steps[4];
        placement_steps(p, steps);
        PRINTF(words[4 * TARGET + 4 + 2 * p], "4x downscale: placement %d, red steps %d %d %d %d", p,
                   steps[0], steps[1], steps[2], steps[3]);
    }
    for (int c = 0; c < 4; c++)
        PRINTF(words[6 * TARGET + 4 + 2 * c], "4x downscale: all samples red %02X", same[c]);
}

static void case_2x_downscale(void) {
    const char *name = "2x downscale";
    SceGxmColorSurface surface;
    if (init_surface(&surface, name, SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE, TARGET) < 0)
        return;
    if (!begin_scene(MODE_2X, name, &surface))
        return;
    for (int order = 0; order < 2; order++) {
        for (int s = 0; s < 2; s++) {
            const unsigned int step = s == order ? 1 : 0;
            sample_rect(programs[MODE_2X], 8 * (4 + 2 * order) + sample_2x[s][0], 8 * 8 + sample_2x[s][1],
                        color_of(0x40 + step, 0xA0 + step));
        }
    }
    end_scene(name);
    for (int order = 0; order < 2; order++)
        PRINTF(words[8 * TARGET + 4 + 2 * order], "2x downscale: red 41 on s%d, 40 on s%d", order, 1 - order);
}

static void case_1x_downscale(void) {
    const char *name = "1x downscale";
    const unsigned int size = TARGET / 2;
    SceGxmColorSurface surface;
    if (init_surface(&surface, name, SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE, size) < 0)
        return;
    if (!begin_scene(MODE_1X, name, &surface))
        return;
    for (int p = 0; p < PLACEMENTS; p++) {
        int steps[4];
        placement_steps(p, steps);
        for (int s = 0; s < 4; s++) {
            const float x = 2 * (2 + p) + (s & 1), y = 2 * 2 + (s >> 1);
            render_rect(programs[MODE_1X], x, y, x + 1, y + 1, 0.5f, color_of(0x40 + steps[s], 0xA0 + steps[s]));
        }
    }
    end_scene(name);
    for (int p = 0; p < PLACEMENTS; p++) {
        int steps[4];
        placement_steps(p, steps);
        PRINTF(words[2 * size + 2 + p], "1x downscale: placement %d, red steps %d %d %d %d", p, steps[0],
                   steps[1], steps[2], steps[3]);
    }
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
        programs[m] = render_color_program_multisample(NULL, modes[m], &error);
        PRINTF(error, "%s: make the color program", mode_names[m]);
        if (created < 0 || programs[m] == NULL)
            test_exit();
    }

    case_4x_none();
    case_4x_downscale();
    case_2x_downscale();
    case_1x_downscale();

    test_exit();
    return 0;
}
