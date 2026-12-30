// Command lists that draw rectangles of 8 by 8 pixels in one color, into the four cells at the top left of a linear
// A8B8G8R8 surface of 64 by 64 pixels, for tests of what a scene does with them. The vertices belong to the test, the
// uniforms are in the memory of the deferred context, so nothing changes under a list that is executed later or again.
#pragma once

#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <stdlib.h>

#include "render.h"
#include "test.h"

#define LIST_CELL 8
#define LIST_CELLS 4
#define LIST_SURFACE 64
#define LIST_RING 4096u
// Memory for lists, each place has a ring for commands, one for vertices and one for fragments
#define LIST_PLACES 4

int sceGxmSetDeferredContextVdmBuffer(SceGxmContext *context, void *mem, unsigned int size);
int sceGxmSetDeferredContextVertexBuffer(SceGxmContext *context, void *mem, unsigned int size);
int sceGxmSetDeferredContextFragmentBuffer(SceGxmContext *context, void *mem, unsigned int size);

enum { LIST_RED, LIST_GREEN, LIST_BLUE, LIST_COLORS };

static const unsigned int list_pixels[LIST_COLORS] = { 0xFF0000FF, 0xFF00FF00, 0xFFFF0000 };
static const char *const list_color_names[LIST_COLORS] = { "red", "green", "blue" };

static struct {
    SceGxmRenderTarget *target;
    SceGxmColorSurface surface;
    volatile unsigned int *pixels;
    SceGxmVertexProgram *vertex_program;
    SceGxmFragmentProgram *fragment_program;
    const SceGxmProgramParameter *matrix, *color;
    char *rings;
    render_texture_vertex *vertices;
    unsigned short *indices;
} lists;

// Prints the result of a step that everything after it needs. The test ends when it fails
static void list_step(const char *name, int error) {
    PRINT(name, error);
    if (error < 0)
        test_exit();
}

// The deferred contexts get their memory from set_list_memory(), so these only run when a list runs out
static void *no_list_memory(void *args, SceSize requested, SceSize *size) {
    (void)args;
    (void)requested;
    *size = 0;
    return NULL;
}

static int create_list_context(void *host_memory, SceGxmContext **context) {
    const SceGxmDeferredContextParams params = {
        .hostMem = host_memory,
        .hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE,
        .vdmCallback = no_list_memory,
        .vertexCallback = no_list_memory,
        .fragmentCallback = no_list_memory,
    };
    return sceGxmCreateDeferredContext(&params, context);
}

static int set_list_memory(SceGxmContext *context, int place) {
    char *const ring = lists.rings + place * 3 * LIST_RING;
    int error = sceGxmSetDeferredContextVdmBuffer(context, ring, LIST_RING);
    if (error == 0)
        error = sceGxmSetDeferredContextVertexBuffer(context, ring + LIST_RING, LIST_RING);
    if (error == 0)
        error = sceGxmSetDeferredContextFragmentBuffer(context, ring + 2 * LIST_RING, LIST_RING);
    return error;
}

// Sets everything that a draw of the list needs, a new deferred context has no viewport and a depth test. A scene must
// have the rows of tiles down to the end of the region clip, also in mode NONE. The cells are in the first one
static void set_list_state(SceGxmContext *context) {
    const float half = LIST_SURFACE / 2.0f;
    sceGxmSetViewport(context, half, half, half, -half, 0, 1);
    sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_NONE, 0, 0, 31, 31);
    sceGxmSetFrontDepthFunc(context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetVertexProgram(context, lists.vertex_program);
    sceGxmSetFragmentProgram(context, lists.fragment_program);
}

static int reserve_list_uniforms(SceGxmContext *context, int color) {
    const float scale = 2.0f / LIST_SURFACE;
    const float matrix[16] = { scale, 0, 0, 0, 0, -scale, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1 };
    const float rgba[4] = { color == LIST_RED, color == LIST_GREEN, color == LIST_BLUE, 1 };
    void *uniforms;
    int error = sceGxmReserveVertexDefaultUniformBuffer(context, &uniforms);
    if (error == 0)
        error = sceGxmSetUniformDataF(uniforms, lists.matrix, 0, 16, matrix);
    if (error == 0)
        error = sceGxmReserveFragmentDefaultUniformBuffer(context, &uniforms);
    if (error == 0)
        error = sceGxmSetUniformDataF(uniforms, lists.color, 0, 4, rgba);
    return error;
}

static int draw_list_vertices(SceGxmContext *context, int cell) {
    const int error = sceGxmSetVertexStream(context, 0, lists.vertices + cell * 4);
    if (error < 0)
        return error;
    return sceGxmDraw(context, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, lists.indices, 4);
}

static int draw_list_cell(SceGxmContext *context, int cell, int color) {
    const int error = reserve_list_uniforms(context, color);
    return error < 0 ? error : draw_list_vertices(context, cell);
}

// Records a list of one cell, in the memory that the context has left
static int record_list(SceGxmContext *context, int cell, int color, SceGxmCommandList *list) {
    int error = sceGxmBeginCommandList(context);
    if (error < 0)
        return error;
    set_list_state(context);
    error = draw_list_cell(context, cell, color);
    const int ended = sceGxmEndCommandList(context, list);
    return error < 0 ? error : ended;
}

static const char *list_cell_color(int cell) {
    const volatile unsigned int *const first = &lists.pixels[cell * LIST_CELL];
    for (int y = 0; y < LIST_SURFACE; y++)
        for (int x = 0; x < LIST_CELL; x++)
            if (first[y * LIST_SURFACE + x] != (y < LIST_CELL ? first[0] : 0))
                return "not one color";
    for (int color = 0; color < LIST_COLORS; color++)
        if (first[0] == list_pixels[color])
            return list_color_names[color];
    return first[0] == 0 ? "-" : "another color";
}

// Whether nothing was drawn next to the cells
static int is_rest_empty(void) {
    for (int y = 0; y < LIST_SURFACE; y++)
        for (int x = LIST_CELLS * LIST_CELL; x < LIST_SURFACE; x++)
            if (lists.pixels[y * LIST_SURFACE + x] != 0)
                return 0;
    return 1;
}

static void clear_list_surface(void) {
    for (int i = 0; i < LIST_SURFACE * LIST_SURFACE; i++)
        lists.pixels[i] = 0;
}

// The error of a scene and the colors of the four cells
static void print_list_cells(const char *name, int error) {
    char line[160];
    const int length = sceClibSnprintf(line, sizeof(line), "%s: 0x%08X, %s %s %s %s%s\n", name, error,
                                       list_cell_color(0), list_cell_color(1), list_cell_color(2), list_cell_color(3),
                                       is_rest_empty() ? "" : " and more");
    test_output(line, length);
}

static void set_up_lists(void) {
    int error;
    list_step("set up rendering", render_init());
    lists.pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, LIST_SURFACE * LIST_SURFACE * 4,
                                         &error);
    list_step("allocate the surface", error);
    lists.rings
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, LIST_PLACES * 3 * LIST_RING, &error);
    list_step("allocate the memory of the lists", error);
    lists.vertices = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 4096, &error);
    list_step("allocate the memory of the vertices", error);
    list_step("create the render target", render_create_target(LIST_SURFACE, LIST_SURFACE, &lists.target));
    list_step("set up the surface",
              sceGxmColorSurfaceInit(&lists.surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                     SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                     LIST_SURFACE, LIST_SURFACE, LIST_SURFACE, (void *)lists.pixels));

    // The helpers have registered clear_f themselves already
    const unsigned int size = sceGxmProgramGetSize(clear_f_gxp);
    SceGxmProgram *const shader = malloc(size);
    list_step("copy the fragment shader", shader == NULL ? -1 : 0);
    sceClibMemcpy(shader, clear_f_gxp, size);
    lists.fragment_program = render_texture_program_from(shader, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    list_step("make the fragment program", error);
    lists.vertex_program = render_texture_vertex_program();
    list_step("make the vertex program", lists.vertex_program == NULL ? -1 : 0);
    lists.matrix = sceGxmProgramFindParameterByName(texture_v_gxp, "wvp");
    lists.color = sceGxmProgramFindParameterByName(shader, "uClearColor");
    list_step("find their uniforms", lists.matrix == NULL || lists.color == NULL ? -1 : 0);

    lists.indices = (unsigned short *)(lists.vertices + LIST_CELLS * 4);
    for (int i = 0; i < 4; i++)
        lists.indices[i] = i;
    for (int i = 0; i < LIST_CELLS * 4; i++) {
        const render_texture_vertex vertex
            = { (i / 4 + (i & 1)) * LIST_CELL, (i >> 1 & 1) * LIST_CELL, 0.5f, 0, 0 };
        lists.vertices[i] = vertex;
    }
}
