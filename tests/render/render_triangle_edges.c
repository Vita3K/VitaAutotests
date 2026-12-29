// Triangle lists of the kind SCE_GXM_PRIMITIVE_TRIANGLE_EDGES, whose indices come in groups of four: the three corners
// of a triangle, and the bits of its edges that can be seen.
//
// Each scene draws to a surface of 64 by 64 pixels that starts as 0 everywhere. The triangle has its corners at the top
// left, the top right and the bottom left, in this order. A line says for the middle of its top, its slope, its left
// side and its inside whether the pixel there was drawn. Lines are three pixels wide.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define ALL_EDGES (SCE_GXM_EDGE_ENABLE_01 | SCE_GXM_EDGE_ENABLE_12 | SCE_GXM_EDGE_ENABLE_20)
#define COLOR 0xFF80C020

static SceGxmRenderTarget *target;
static SceGxmColorSurface surface;
static SceGxmFragmentProgram *program;
static volatile unsigned int *pixels;
static unsigned short *indices16;
static unsigned int *indices32;

static void check(const char *step, int result) {
    if (result >= 0)
        return;
    PRINT(step, result);
    test_exit();
}

static int is_drawn(int x, int y) {
    return pixels[y * SIZE + x] != 0;
}

// Draws one or two triangles, the second one in the lower right with all of its edges
static void draw(const char *name, SceGxmPolygonMode mode, SceGxmIndexFormat format, unsigned int edges, int count) {
    static const render_color_vertex vertices[6] = {
        { 4.5f, 4.5f, 0.5f, COLOR },   { 44.5f, 4.5f, 0.5f, COLOR },  { 4.5f, 44.5f, 0.5f, COLOR },
        { 60.5f, 60.5f, 0.5f, COLOR }, { 36.5f, 60.5f, 0.5f, COLOR }, { 60.5f, 36.5f, 0.5f, COLOR },
    };
    for (int i = 0; i < SIZE * SIZE; i++)
        pixels[i] = 0;
    for (int i = 0; i < 2 * 4; i++) {
        const unsigned int index = i % 4 == 3 ? (i < 4 ? edges : ALL_EDGES) : (unsigned int)(i - i / 4);
        indices16[i] = index;
        indices32[i] = index;
    }
    check("begin the scene", render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE));
    // Sets the program, the vertices and the uniforms of the draw after it, and draws nothing itself
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_NEVER);
    render_colored(program, SCE_GXM_PRIMITIVE_TRIANGLES, vertices, 6);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontPolygonMode(render_context, mode);
    sceGxmSetFrontPointLineWidth(render_context, 3);
    const void *indices = format == SCE_GXM_INDEX_FORMAT_U16 ? (const void *)indices16 : (const void *)indices32;
    check("draw", sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLE_EDGES, format, indices, count * 4));
    sceGxmSetFrontPolygonMode(render_context, SCE_GXM_POLYGON_MODE_TRIANGLE_FILL);
    sceGxmSetFrontPointLineWidth(render_context, 1);
    check("end the scene", render_end_surface());

    char line[200];
    int length = sceClibSnprintf(line, sizeof(line), "%s, edges %x: top %d, slope %d, left %d, inside %d", name,
                                 edges >> 8, is_drawn(24, 4), is_drawn(24, 24), is_drawn(4, 24), is_drawn(14, 14));
    if (count == 2)
        length += sceClibSnprintf(line + length, sizeof(line) - length,
                                  ", second: bottom %d, slope %d, right %d, inside %d", is_drawn(48, 60),
                                  is_drawn(48, 48), is_drawn(60, 48), is_drawn(54, 54));
    length += sceClibSnprintf(line + length, sizeof(line) - length, "\n");
    test_output(line, length);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    void *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SIZE * SIZE * 4, &error);
    check("allocate the surface", error);
    pixels = memory;
    check("create the render target", render_create_target(SIZE, SIZE, &target));
    check("init the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE,
                                 memory));
    program = render_color_program(NULL);
    check("create the program", program == NULL ? -1 : 0);
    indices16 = render_texture_memory(8 * sizeof(*indices16));
    indices32 = render_texture_memory(8 * sizeof(*indices32));
    check("allocate the indices", indices16 == NULL || indices32 == NULL ? -1 : 0);

    draw("filled", SCE_GXM_POLYGON_MODE_TRIANGLE_FILL, SCE_GXM_INDEX_FORMAT_U16, ALL_EDGES, 1);
    draw("filled", SCE_GXM_POLYGON_MODE_TRIANGLE_FILL, SCE_GXM_INDEX_FORMAT_U16, 0, 1);
    draw("filled, 32 bit indices", SCE_GXM_POLYGON_MODE_TRIANGLE_FILL, SCE_GXM_INDEX_FORMAT_U32, ALL_EDGES, 1);
    draw("two filled", SCE_GXM_POLYGON_MODE_TRIANGLE_FILL, SCE_GXM_INDEX_FORMAT_U16, SCE_GXM_EDGE_ENABLE_01, 2);
    for (unsigned int edges = 0; edges < 8; edges++)
        draw("lines", SCE_GXM_POLYGON_MODE_TRIANGLE_LINE, SCE_GXM_INDEX_FORMAT_U16, edges << 8, 1);
    draw("lines, 32 bit indices", SCE_GXM_POLYGON_MODE_TRIANGLE_LINE, SCE_GXM_INDEX_FORMAT_U32, SCE_GXM_EDGE_ENABLE_12,
         1);
    draw("two with lines", SCE_GXM_POLYGON_MODE_TRIANGLE_LINE, SCE_GXM_INDEX_FORMAT_U16, SCE_GXM_EDGE_ENABLE_20, 2);
    test_exit();
    return 0;
}
