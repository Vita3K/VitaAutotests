// The width of lines, and of the edges and corners of triangles in the modes TRIANGLE_LINE and TRIANGLE_POINT, in a
// multisampled surface that keeps its samples. The width is in pixels, and each pixel has two columns and two rows in
// that surface.
//
// Each scene draws to a surface that starts as 0 everywhere, for 64 by 64 pixels. Its line has the first and the last
// column and row of what was drawn in the surface, and how much that is. Lines go from side to side, and only one edge
// of a triangle can be seen.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define COLOR 0xFF80C020

typedef struct layout {
    const char *name;
    SceGxmMultisampleMode multisample;
    // The size of the surface
    int width, height;
} layout;

static const layout layouts[] = {
    { "1 sample", SCE_GXM_MULTISAMPLE_NONE, SIZE, SIZE },
    { "4 samples", SCE_GXM_MULTISAMPLE_4X, 2 * SIZE, 2 * SIZE },
};
#define LAYOUTS ((int)(sizeof(layouts) / sizeof(layouts[0])))

typedef struct shape {
    const char *name;
    SceGxmPrimitiveType type;
    SceGxmPolygonMode mode;
    int count;
    render_color_vertex vertices[3];
} shape;

static const shape shapes[] = {
    { "line from left to right", SCE_GXM_PRIMITIVE_LINES, SCE_GXM_POLYGON_MODE_LINE, 2,
      { { -8, 32.5f, 0.5f, COLOR }, { 72, 32.5f, 0.5f, COLOR } } },
    { "line from top to bottom", SCE_GXM_PRIMITIVE_LINES, SCE_GXM_POLYGON_MODE_LINE, 2,
      { { 32.5f, -8, 0.5f, COLOR }, { 32.5f, 72, 0.5f, COLOR } } },
    { "upper edge", SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_POLYGON_MODE_TRIANGLE_LINE, 3,
      { { -100, 16.5f, 0.5f, COLOR }, { 200, 16.5f, 0.5f, COLOR }, { 50, 300, 0.5f, COLOR } } },
    { "left edge", SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_POLYGON_MODE_TRIANGLE_LINE, 3,
      { { 16.5f, -100, 0.5f, COLOR }, { 16.5f, 200, 0.5f, COLOR }, { 300, 50, 0.5f, COLOR } } },
    { "corners", SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_POLYGON_MODE_TRIANGLE_POINT, 3,
      { { 16.5f, 16.5f, 0.5f, COLOR }, { 48.5f, 16.5f, 0.5f, COLOR }, { 16.5f, 48.5f, 0.5f, COLOR } } },
};
#define SHAPES ((int)(sizeof(shapes) / sizeof(shapes[0])))

static const unsigned int widths[] = { 1, 3, 5 };
#define WIDTHS ((int)(sizeof(widths) / sizeof(widths[0])))

static void check(const char *step, int result) {
    if (result >= 0)
        return;
    PRINT(step, result);
    test_exit();
}

static void draw(const layout *output, const shape *drawn, unsigned int width, SceGxmRenderTarget *target,
                 SceGxmFragmentProgram *program, const SceGxmColorSurface *surface, volatile unsigned int *pixels) {
    for (int i = 0; i < output->width * output->height; i++)
        pixels[i] = 0;
    check("begin the scene", render_begin_surface(target, NULL, surface, NULL, SIZE, SIZE));
    sceGxmSetFrontPolygonMode(render_context, drawn->mode);
    sceGxmSetFrontPointLineWidth(render_context, width);
    render_colored(program, drawn->type, drawn->vertices, drawn->count);
    sceGxmSetFrontPolygonMode(render_context, SCE_GXM_POLYGON_MODE_TRIANGLE_FILL);
    sceGxmSetFrontPointLineWidth(render_context, 1);
    check("end the scene", render_end_surface());

    int left = output->width, right = -1, top = output->height, bottom = -1, count = 0;
    for (int y = 0; y < output->height; y++) {
        for (int x = 0; x < output->width; x++) {
            if (pixels[y * output->width + x] == 0)
                continue;
            left = x < left ? x : left;
            right = x > right ? x : right;
            top = y < top ? y : top;
            bottom = y > bottom ? y : bottom;
            count++;
        }
    }
    char line[200];
    int length = sceClibSnprintf(line, sizeof(line), "%s, %s, width %d: columns %d to %d, rows %d to %d, %d drawn\n",
                                 output->name, drawn->name, width, left, right, top, bottom, count);
    test_output(line, length);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    for (int i = 0; i < LAYOUTS; i++) {
        const layout *const output = &layouts[i];
        int error = 0;
        void *pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                             output->width * output->height * 4, &error);
        check("allocate the surface", error);
        SceGxmRenderTarget *target;
        check("create the render target", render_create_target_multisample(SIZE, SIZE, output->multisample, &target));
        SceGxmColorSurface surface;
        check("init the surface",
              sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                     SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                     output->width, output->height, output->width, pixels));
        SceGxmFragmentProgram *program = render_color_program_multisample(NULL, output->multisample, &error);
        check("create the program", error);
        for (int s = 0; s < SHAPES; s++) {
            for (int w = 0; w < WIDTHS; w++)
                draw(output, &shapes[s], widths[w], target, program, &surface, pixels);
        }
    }
    test_exit();
    return 0;
}
