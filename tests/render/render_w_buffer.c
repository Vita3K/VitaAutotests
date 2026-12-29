// The depth that scenes store with W buffering, and where they draw with W clamping.
//
// The color surface is A8B8G8R8 and the depth surface DF32, both linear with 64 by 32 pixels. The test function of the
// depth is ALWAYS unless a case says otherwise, and depth is written.
// - W buffering: 8 rectangles of 8 by 32 pixels next to each other, all vertices of each with the same w and z. A line
//   has the depth in the middle of each of them in ten thousandths, or -1 where nothing was drawn. A rectangle over
//   the whole surface has a w that goes from 1 at its left to 4 at its right. The last case draws three rectangles over
//   each other with the function LESS, and prints the color that is left.
// - W clamping: a rectangle from column 16 to 48 with a w of 0.5 or 2 for all of its vertices. A line has the first
//   column that was drawn, how many were, and the depth in the middle.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 64
#define HEIGHT 32
#define BLOCKS 8
#define BLOCK (WIDTH / BLOCKS)
#define MIDDLE (HEIGHT / 2 * WIDTH)
#define WHITE 0xFFFFFFFF
#define DEFAULT_CLAMP 0.00001f

static const float all_w[BLOCKS] = { 0.25f, 0.5f, 1.0f, 1.5f, 2.0f, 4.0f, 10.0f, 1000.0f };

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static volatile unsigned int *colors;
static volatile float *depths;

static void check(const char *step, int result) {
    if (result >= 0)
        return;
    PRINT(step, result);
    test_exit();
}

static void begin(float z_offset, float z_scale) {
    for (int i = 0; i < WIDTH * HEIGHT; i++) {
        colors[i] = 0;
        depths[i] = -1.0f;
    }
    SceGxmColorSurface color;
    check("init the color surface",
          sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH, HEIGHT,
                                 WIDTH, (void *)colors));
    SceGxmDepthStencilSurface depth;
    check("init the depth surface",
          sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR,
                                        WIDTH, (void *)depths, NULL));
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    check("begin the scene", render_begin_surface(target, NULL, &color, &depth, WIDTH, HEIGHT));
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetViewport(render_context, WIDTH / 2.0f, WIDTH / 2.0f, HEIGHT / 2.0f, -(HEIGHT / 2.0f), z_offset, z_scale);
}

static void end(void) {
    check("draw", render_end_surface());
    render_set_transform(NULL);
}

// Draws from x0 to x1 over the full height. The w of the vertices goes from w0 at x0 to w1 at x1, and depth is z / w.
static void draw(float x0, float x1, float w0, float w1, float depth, unsigned int color) {
    static float matrix[16];
    // A vertex has x * w, y * w and w, all in pixels
    sceClibMemset(matrix, 0, sizeof(matrix));
    matrix[0] = 2.0f / WIDTH;
    matrix[5] = -2.0f / HEIGHT;
    matrix[8] = -1;
    matrix[9] = 1;
    matrix[10] = depth;
    matrix[11] = 1;
    render_set_transform(matrix);
    const render_color_vertex vertices[4] = {
        { x0 * w0, 0, w0, color },
        { x1 * w1, 0, w1, color },
        { x0 * w0, HEIGHT * w0, w0, color },
        { x1 * w1, HEIGHT * w1, w1, color },
    };
    render_colored(program, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, vertices, 4);
}

static int get_number(float value) {
    return value < 0 ? -(int)(-value * 10000 + 0.5f) : (int)(value * 10000 + 0.5f);
}

static int get_depth(int column) {
    return colors[MIDDLE + column] == 0 ? -1 : get_number(depths[MIDDLE + column]);
}

static void draw_blocks(const char *name, SceGxmWBufferMode mode, float z_offset, float z_scale, float depth) {
    begin(z_offset, z_scale);
    sceGxmSetWBufferEnable(render_context, mode);
    for (int i = 0; i < BLOCKS; i++)
        draw(i * BLOCK, (i + 1) * BLOCK, all_w[i], all_w[i], depth, WHITE);
    end();
    char line[200];
    int length = sceClibSnprintf(line, sizeof(line), "%s:", name);
    for (int i = 0; i < BLOCKS; i++)
        length += sceClibSnprintf(line + length, sizeof(line) - length, " %d", get_depth(i * BLOCK + BLOCK / 2));
    length += sceClibSnprintf(line + length, sizeof(line) - length, "\n");
    test_output(line, length);
}

static void draw_slope(const char *name, SceGxmWBufferMode mode) {
    begin(0, 1);
    sceGxmSetWBufferEnable(render_context, mode);
    draw(0, WIDTH, 1, 4, 0.75f, WHITE);
    end();
    char line[200];
    const int length = sceClibSnprintf(line, sizeof(line), "%s: %d %d %d %d\n", name, get_depth(4), get_depth(20),
                                       get_depth(36), get_depth(52));
    test_output(line, length);
}

static void draw_over(const char *name, SceGxmWBufferMode mode) {
    begin(0, 1);
    sceGxmSetWBufferEnable(render_context, mode);
    draw(0, WIDTH, 2, 2, 0.5f, 0xFF0000FF);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_LESS);
    draw(0, WIDTH, 1, 1, 0.4f, 0xFF00FF00);
    draw(0, WIDTH, 4, 4, 0.6f, 0xFFFF0000);
    end();
    PRINT(name, colors[MIDDLE]);
}

static void draw_clamped(const char *name, SceGxmWClampMode mode, float clamp, float w, SceGxmWBufferMode buffer) {
    begin(0, 1);
    sceGxmSetWBufferEnable(render_context, buffer);
    sceGxmSetWClampEnable(render_context, mode);
    sceGxmSetWClampValue(render_context, clamp);
    draw(16, 48, w, w, 0.25f, WHITE);
    end();
    sceGxmSetWClampEnable(render_context, SCE_GXM_WCLAMP_MODE_ENABLED);
    sceGxmSetWClampValue(render_context, DEFAULT_CLAMP);
    int first = -1, count = 0;
    for (int i = 0; i < WIDTH; i++) {
        if (colors[MIDDLE + i] == 0)
            continue;
        if (count++ == 0)
            first = i;
    }
    char line[200];
    const int length = sceClibSnprintf(line, sizeof(line), "%s: from %d, %d columns, depth %d\n", name, first, count,
                                       get_depth(WIDTH / 2));
    test_output(line, length);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    colors = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, WIDTH * HEIGHT * 4, &error);
    check("allocate the color surface", error);
    depths = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, WIDTH * HEIGHT * 4, &error);
    check("allocate the depth surface", error);
    check("create the render target", render_create_target(WIDTH, HEIGHT, &target));
    program = render_color_program(NULL);
    check("create the program", program == NULL ? -1 : 0);

    draw_blocks("off, z / w 0.25", SCE_GXM_WBUFFER_DISABLED, 0, 1, 0.25f);
    draw_blocks("on, z / w 0.25", SCE_GXM_WBUFFER_ENABLED, 0, 1, 0.25f);
    draw_blocks("on, z / w 0.25, offset 0.5, scale 0.25", SCE_GXM_WBUFFER_ENABLED, 0.5f, 0.25f, 0.25f);
    draw_blocks("on, z / w 0.25, offset 1, scale -1", SCE_GXM_WBUFFER_ENABLED, 1, -1, 0.25f);
    draw_blocks("on, z / w -0.5", SCE_GXM_WBUFFER_ENABLED, 0, 1, -0.5f);
    draw_blocks("on, z / w 2", SCE_GXM_WBUFFER_ENABLED, 0, 1, 2);
    draw_blocks("on, z / w -2", SCE_GXM_WBUFFER_ENABLED, 0, 1, -2);
    draw_slope("off, w from 1 to 4", SCE_GXM_WBUFFER_DISABLED);
    draw_slope("on, w from 1 to 4", SCE_GXM_WBUFFER_ENABLED);
    draw_over("off, the color of three rectangles", SCE_GXM_WBUFFER_DISABLED);
    draw_over("on, the color of three rectangles", SCE_GXM_WBUFFER_ENABLED);

    draw_clamped("not clamped, w 0.5", SCE_GXM_WCLAMP_MODE_DISABLED, 1, 0.5f, SCE_GXM_WBUFFER_DISABLED);
    draw_clamped("clamped to 1, w 0.5", SCE_GXM_WCLAMP_MODE_ENABLED, 1, 0.5f, SCE_GXM_WBUFFER_DISABLED);
    draw_clamped("clamped to 1, w 2", SCE_GXM_WCLAMP_MODE_ENABLED, 1, 2, SCE_GXM_WBUFFER_DISABLED);
    draw_clamped("clamped to 1, w 0.5, with W buffering", SCE_GXM_WCLAMP_MODE_ENABLED, 1, 0.5f,
                 SCE_GXM_WBUFFER_ENABLED);
    test_exit();
    return 0;
}
