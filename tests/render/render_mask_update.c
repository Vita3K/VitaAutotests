// Mask updates, which are draws with a program from sceGxmShaderPatcherCreateMaskUpdateFragmentProgram(). Every sample
// has a mask bit, and a draw does nothing to the samples where it is 0: no color, no depth, no stencil, and the
// visibility test doesn't count them. A mask update sets the bit of the samples it covers, to 0 with the stencil
// function NEVER and to 1 with ALWAYS. It has no depth and stencil tests, and it writes no depth or stencil. A scene
// starts with the background mask of its depth stencil surface. Mask updates need a surface with a mask bit, which the
// formats DF32M and DF32M_S8 have.
// All scenes draw into a linear A8B8G8R8 surface of 64 by 64 pixels that starts with 0 everywhere. A scene is printed
// as 8 rows of 8 letters, one for each cell of 8 by 8 pixels: R, G or B when the whole cell has that color, a dot when
// it is still 0, a question mark for anything else. The scenes:
// - "window": the mask is 0 everywhere and then 1 in the middle, a green rectangle over everything
// - "hole": the mask is 0 in the middle, green everywhere
// - "program first": the hole again, with the mask update program set before the stencil function. The other scenes set
//   the stencil function first
// - "background mask 0": the scene starts with 0, the middle gets 1, green everywhere
// - "changed between draws": green everywhere, 0 in the left half, red everywhere, 0 everywhere and 1 in the top left
//   quarter, blue everywhere
// - "depth function NEVER": the depth test would fail for the draw that sets the mask to 0 in the left half, green
//   everywhere
// - "nothing else written": the draw that sets the mask to 1 has a nearer depth with depth writes on, and stencil
//   operations that replace the stencil. Green everywhere, which needs the first depth and stencil
// - "stencil test after it": red in the top half, with a stencil of 1, 0 in the left half, green everywhere where the
//   stencil is 1
// - "depth writes stay off": they are off before a mask of 0 in the left half. Then red with a nearer depth everywhere,
//   and green that needs the first depth
// - "masked out samples": 0 in the left half, red everywhere, which writes a nearer depth and another stencil. Then 1
//   everywhere, green that needs the first depth, blue in the lower half that needs the other stencil
// - "region clip": the draw that sets the mask to 0 everywhere has a region clip of the left half, green everywhere
// - "next scene": one scene only sets the mask to 0 everywhere, the next one draws green everywhere
// - "visible samples": the window with a visibility test for the green draw, the sum of the counters of the four cores
// - "4 samples": 4 samples a pixel on a surface of 128 by 128 pixels that gets every sample, a mask of 0 down to the
//   middle of the row 20, green everywhere. It prints pixels of the rows 39 to 42
#include <stdbool.h>

#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define HALF (SIZE / 2)
#define CELL 8
#define CELLS (SIZE / CELL)
#define PIXELS (SIZE * SIZE)
#define CORES 4

#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u

// The vitasdk headers don't have it
void sceGxmDepthStencilSurfaceSetBackgroundMask(SceGxmDepthStencilSurface *surface, bool backgroundMask);

static volatile unsigned int *pixels;
static volatile unsigned int *counters;
static SceGxmColorSurface surface;
static SceGxmDepthStencilSurface depth_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static SceGxmFragmentProgram *mask_program;

static void set_depth(SceGxmDepthFunc func, SceGxmDepthWriteMode write) {
    sceGxmSetFrontDepthFunc(render_context, func);
    sceGxmSetBackDepthFunc(render_context, func);
    sceGxmSetFrontDepthWriteEnable(render_context, write);
    sceGxmSetBackDepthWriteEnable(render_context, write);
}

// All stencil operations are op
static void set_stencil(SceGxmStencilFunc func, SceGxmStencilOp op, unsigned int ref) {
    sceGxmSetFrontStencilFunc(render_context, func, op, op, op, 0xFF, 0xFF);
    sceGxmSetBackStencilFunc(render_context, func, op, op, op, 0xFF, 0xFF);
    sceGxmSetFrontStencilRef(render_context, ref);
    sceGxmSetBackStencilRef(render_context, ref);
}

static void rect(float x, float y, float width, float height, float depth, unsigned int color) {
    render_rect(program, x, y, x + width, y + height, depth, color);
}

static void fill(unsigned int color) {
    rect(0, 0, SIZE, SIZE, 0.5f, color);
}

// Sets the mask bit of a rectangle to bit
static void set_mask(int bit, float x, float y, float width, float height) {
    set_stencil(bit ? SCE_GXM_STENCIL_FUNC_ALWAYS : SCE_GXM_STENCIL_FUNC_NEVER, SCE_GXM_STENCIL_OP_KEEP, 0);
    render_rect(mask_program, x, y, x + width, y + height, 0.5f, 0);
    set_stencil(SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP, 0);
}

static void set_window(void) {
    set_mask(0, 0, 0, SIZE, SIZE);
    set_mask(1, 16, 16, 32, 32);
}

static void clear_pixels(void) {
    for (int i = 0; i < PIXELS; i++)
        pixels[i] = 0;
}

static void begin(const SceGxmDepthStencilSurface *depth) {
    clear_pixels();
    render_begin_surface(target, NULL, &surface, depth, SIZE, SIZE);
}

static char letter_of_cell(int column, int row) {
    const unsigned int first = pixels[row * CELL * SIZE + column * CELL];
    for (int y = row * CELL; y < (row + 1) * CELL; y++) {
        for (int x = column * CELL; x < (column + 1) * CELL; x++) {
            if (pixels[y * SIZE + x] != first)
                return '?';
        }
    }
    switch (first) {
    case 0: return '.';
    case RED: return 'R';
    case GREEN: return 'G';
    case BLUE: return 'B';
    default: return '?';
    }
}

static void print_cells(const char *name) {
    char line[160];
    int length = sceClibSnprintf(line, sizeof(line), "%s:", name);
    for (int row = 0; row < CELLS; row++) {
        line[length++] = ' ';
        for (int column = 0; column < CELLS; column++)
            line[length++] = letter_of_cell(column, row);
    }
    length += sceClibSnprintf(line + length, sizeof(line) - length, "\n");
    test_output(line, length);
}

static void end(const char *name) {
    const int result = render_end_surface();
    if (result < 0)
        PRINTF(result, "%s", name);
    else
        print_cells(name);
}

static void single_scenes(void) {
    begin(&depth_surface);
    set_window();
    fill(GREEN);
    end("window");

    begin(&depth_surface);
    set_mask(0, 16, 16, 32, 32);
    fill(GREEN);
    end("hole");

    begin(&depth_surface);
    sceGxmSetFragmentProgram(render_context, mask_program);
    set_mask(0, 16, 16, 32, 32);
    fill(GREEN);
    end("program first");

    sceGxmDepthStencilSurfaceSetBackgroundMask(&depth_surface, false);
    begin(&depth_surface);
    set_mask(1, 16, 16, 32, 32);
    fill(GREEN);
    end("background mask 0");
    sceGxmDepthStencilSurfaceSetBackgroundMask(&depth_surface, true);

    begin(&depth_surface);
    fill(GREEN);
    set_mask(0, 0, 0, HALF, SIZE);
    fill(RED);
    set_mask(0, 0, 0, SIZE, SIZE);
    set_mask(1, 0, 0, HALF, HALF);
    fill(BLUE);
    end("changed between draws");

    begin(&depth_surface);
    set_depth(SCE_GXM_DEPTH_FUNC_NEVER, SCE_GXM_DEPTH_WRITE_DISABLED);
    set_mask(0, 0, 0, HALF, SIZE);
    set_depth(SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_WRITE_DISABLED);
    fill(GREEN);
    end("depth function NEVER");

    begin(&depth_surface);
    set_depth(SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_WRITE_ENABLED);
    set_stencil(SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE, 1);
    render_rect(mask_program, 0, 0, HALF, SIZE, 0.25f, 0);
    set_depth(SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_DEPTH_WRITE_DISABLED);
    set_stencil(SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP, 0);
    fill(GREEN);
    end("nothing else written");

    begin(&depth_surface);
    set_stencil(SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE, 1);
    rect(0, 0, SIZE, HALF, 0.5f, RED);
    set_mask(0, 0, 0, HALF, SIZE);
    set_stencil(SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP, 1);
    fill(GREEN);
    end("stencil test after it");

    begin(&depth_surface);
    set_depth(SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_DEPTH_WRITE_DISABLED);
    set_mask(0, 0, 0, HALF, SIZE);
    rect(0, 0, SIZE, SIZE, 0.25f, RED);
    fill(GREEN);
    end("depth writes stay off");

    begin(&depth_surface);
    set_mask(0, 0, 0, HALF, SIZE);
    set_depth(SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_WRITE_ENABLED);
    set_stencil(SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE, 1);
    rect(0, 0, SIZE, SIZE, 0.25f, RED);
    set_mask(1, 0, 0, SIZE, SIZE);
    set_depth(SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_DEPTH_WRITE_DISABLED);
    fill(GREEN);
    set_depth(SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_WRITE_DISABLED);
    set_stencil(SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP, 1);
    rect(0, HALF, SIZE, HALF, 0.5f, BLUE);
    end("masked out samples");

    begin(&depth_surface);
    sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, HALF - 1, SIZE - 1);
    set_mask(0, 0, 0, SIZE, SIZE);
    sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, SIZE - 1, SIZE - 1);
    fill(GREEN);
    end("region clip");
}

static void next_scene(void) {
    begin(&depth_surface);
    set_mask(0, 0, 0, SIZE, SIZE);
    end("next scene, first");
    begin(&depth_surface);
    fill(GREEN);
    end("next scene");
}

static void visible_samples(void) {
    for (int i = 0; i < CORES * 4; i++)
        counters[i] = 0;
    sceGxmSetVisibilityBuffer(render_context, (void *)counters, 16);
    begin(&depth_surface);
    set_window();
    sceGxmSetFrontVisibilityTestIndex(render_context, 0);
    sceGxmSetFrontVisibilityTestOp(render_context, SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
    sceGxmSetFrontVisibilityTestEnable(render_context, SCE_GXM_VISIBILITY_TEST_ENABLED);
    fill(GREEN);
    sceGxmSetFrontVisibilityTestEnable(render_context, SCE_GXM_VISIBILITY_TEST_DISABLED);
    render_end_surface();
    unsigned int sum = 0;
    for (int core = 0; core < CORES; core++)
        sum += counters[core * 4];
    PRINT("visible samples", sum);
}

static void multisampled_scene(void *depth_memory) {
    SceGxmColorSurface all_samples;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmColorSurfaceInit(&all_samples, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE * 2,
                                       SIZE * 2, SIZE * 2, (void *)pixels);
    if (error >= 0)
        error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, SIZE * 2, depth_memory, NULL);
    SceGxmRenderTarget *multisampled_target = NULL;
    if (error >= 0)
        error = render_create_target_multisample(SIZE, SIZE, SCE_GXM_MULTISAMPLE_4X, &multisampled_target);
    SceGxmFragmentProgram *multisampled = NULL;
    if (error >= 0)
        multisampled = render_color_program_multisample(NULL, SCE_GXM_MULTISAMPLE_4X, &error);
    if (error >= 0) {
        for (int i = 0; i < PIXELS * 4; i++)
            pixels[i] = 0;
        render_begin_surface(multisampled_target, NULL, &all_samples, &depth, SIZE, SIZE);
        set_mask(0, 0, 0, SIZE, 20.5f);
        render_rect(multisampled, 0, 0, SIZE, SIZE, 0.5f, GREEN);
        error = render_end_surface();
    }
    PRINT("4 samples", error);
    for (int y = 39; y <= 42 && error >= 0; y++)
        PRINTF(pixels[y * SIZE * 2 + 16], "4 samples: pixel (16, %d)", y);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, PIXELS * 4 * 4, &error);
    void *depth_memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, PIXELS * 4 * 4, &error);
    void *stencil_memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, PIXELS, &error);
    counters = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, CORES * 16, &error);
    PRINT("make the memory", error);
    if (pixels == NULL || depth_memory == NULL || stencil_memory == NULL || counters == NULL)
        test_exit();
    PRINT("make the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE,
                                 (void *)pixels));
    PRINT("make the depth surface",
          sceGxmDepthStencilSurfaceInit(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M_S8,
                                        SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, SIZE, depth_memory, stencil_memory));
    PRINT("make the render target", render_create_target(SIZE, SIZE, &target));
    program = render_color_program(NULL);
    mask_program = render_mask_update_program(&error);
    PRINT("make the mask update program", error);
    if (target == NULL || program == NULL || mask_program == NULL)
        test_exit();

    single_scenes();
    next_scene();
    visible_samples();
    multisampled_scene(depth_memory);

    test_exit();
    return 0;
}
