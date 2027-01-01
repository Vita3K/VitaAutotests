// Command lists that draw rectangles of 8 by 8 pixels in one color, into the four cells at the top left of a linear
// A8B8G8R8 surface of 64 by 64 pixels, for tests of what a scene does with them. The vertices belong to the test, the
// uniforms are in the memory of the deferred context, so nothing changes under a list that is executed later or again.
#pragma once

#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <stdlib.h>

#include "../gxm/deferred_prototypes.h"
#include "render.h"
#include "test.h"

#define LIST_CELL 8
#define LIST_CELLS 4
#define LIST_SURFACE 64
// Memory for lists, each place has a ring for commands, one for vertices and one for fragments. A test can define its
// own size of the rings and its own number of places
#ifndef LIST_RING
#define LIST_RING 4096u
#endif
#ifndef LIST_PLACES
#define LIST_PLACES 4
#endif
// Between two rings, so that the end of one isn't the start of the next one
#define LIST_GAP 64u

enum { LIST_COMMANDS, LIST_VERTEX, LIST_FRAGMENT, LIST_RINGS };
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
    // The context that got the memory of each place last
    const SceGxmContext *users[LIST_PLACES];
    render_texture_vertex *vertices;
    unsigned short *indices;
} lists;

// Prints the result of a step that everything after it needs. The test ends when it isn't 0
static void list_step(const char *name, int error) {
    PRINT(name, error);
    if (error != 0)
        test_exit();
}

// The deferred contexts get their memory from set_list_memory(), so these only run when a list runs out
static void *no_list_memory(void *args, SceSize requested, SceSize *size) {
    (void)args;
    (void)requested;
    *size = 0;
    return NULL;
}

// The context has the memory of no place any more
static void forget_list_memory(const SceGxmContext *context) {
    for (int i = 0; i < LIST_PLACES; i++)
        if (lists.users[i] == context)
            lists.users[i] = NULL;
}

// A creation that returns 0 has to give a context. It has no memory yet, also when it's where a destroyed one was
static int create_list_context(void *host_memory, SceGxmContext **context) {
    const SceGxmDeferredContextParams params = {
        .hostMem = host_memory,
        .hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE,
        .vdmCallback = no_list_memory,
        .vertexCallback = no_list_memory,
        .fragmentCallback = no_list_memory,
    };
    *context = NULL;
    const int error = sceGxmCreateDeferredContext(&params, context);
    forget_list_memory(*context);
    return error == 0 && *context == NULL ? -1 : error;
}

// The start of the ring of this kind of a place
static char *list_ring(int place, int kind) {
    return lists.rings + (place * LIST_RINGS + kind) * (LIST_RING + LIST_GAP);
}

static int set_list_memory(SceGxmContext *context, int place) {
    forget_list_memory(context);
    lists.users[place] = context;
    int error = sceGxmSetDeferredContextVdmBuffer(context, list_ring(place, LIST_COMMANDS), LIST_RING);
    if (error == 0)
        error = sceGxmSetDeferredContextVertexBuffer(context, list_ring(place, LIST_VERTEX), LIST_RING);
    if (error == 0)
        error = sceGxmSetDeferredContextFragmentBuffer(context, list_ring(place, LIST_FRAGMENT), LIST_RING);
    return error;
}

// Whether a uniform buffer of this size is completely in the ring for its stage that the context has, at a multiple of
// 4, so its floats can be written. A wrong one may be anywhere
static int is_in_list_ring(const SceGxmContext *context, int kind, const void *uniforms, unsigned int size) {
    for (int place = 0; place < LIST_PLACES; place++) {
        const unsigned int offset = (unsigned int)uniforms - (unsigned int)list_ring(place, kind);
        if (lists.users[place] == context)
            return offset % 4 == 0 && offset <= LIST_RING && size <= LIST_RING - offset;
    }
    return 0;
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

// Reserves both uniform buffers and writes them. A reservation that returns 0 has to give a buffer in the right ring.
// The default uniform buffers of these programs have nothing but the matrix and the color
static int reserve_list_uniforms(SceGxmContext *context, int color) {
    const float scale = 2.0f / LIST_SURFACE;
    const float matrix[16] = { scale, 0, 0, 0, 0, -scale, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1 };
    const float rgba[4] = { color == LIST_RED, color == LIST_GREEN, color == LIST_BLUE, 1 };
    void *uniforms = NULL;
    int error = sceGxmReserveVertexDefaultUniformBuffer(context, &uniforms);
    if (error == 0)
        error = is_in_list_ring(context, LIST_VERTEX, uniforms, sizeof(matrix))
                    ? sceGxmSetUniformDataF(uniforms, lists.matrix, 0, 16, matrix)
                    : -1;
    uniforms = NULL;
    if (error == 0)
        error = sceGxmReserveFragmentDefaultUniformBuffer(context, &uniforms);
    if (error == 0)
        error = is_in_list_ring(context, LIST_FRAGMENT, uniforms, sizeof(rgba))
                    ? sceGxmSetUniformDataF(uniforms, lists.color, 0, 4, rgba)
                    : -1;
    return error;
}

static int draw_list_vertices(SceGxmContext *context, int cell) {
    const int error = sceGxmSetVertexStream(context, 0, lists.vertices + cell * 4);
    if (error != 0)
        return error;
    return sceGxmDraw(context, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, lists.indices, 4);
}

static int draw_list_cell(SceGxmContext *context, int cell, int color) {
    const int error = reserve_list_uniforms(context, color);
    return error != 0 ? error : draw_list_vertices(context, cell);
}

// Records a list of one cell, in the memory that the context has left
static inline int record_list(SceGxmContext *context, int cell, int color, SceGxmCommandList *list) {
    int error = sceGxmBeginCommandList(context);
    if (error != 0)
        return error;
    set_list_state(context);
    error = draw_list_cell(context, cell, color);
    const int ended = render_end_list(context, list);
    return error != 0 ? error : ended;
}

static const char *list_color_name(unsigned int pixel) {
    for (int color = 0; color < LIST_COLORS; color++)
        if (pixel == list_pixels[color])
            return list_color_names[color];
    return pixel == 0 ? "-" : "another color";
}

static const char *list_cell_color(int cell) {
    const volatile unsigned int *const first = &lists.pixels[cell * LIST_CELL];
    for (int y = 0; y < LIST_SURFACE; y++)
        for (int x = 0; x < LIST_CELL; x++)
            if (first[y * LIST_SURFACE + x] != (y < LIST_CELL ? first[0] : 0))
                return "not one color";
    return list_color_name(first[0]);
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

// Clears the surface and starts a scene for it, without the state that render_begin_surface() sets, because lists have
// their own. When that fails, there is no scene to execute lists in or to end
static inline int begin_list_scene(const SceGxmValidRegion *region, const SceGxmDepthStencilSurface *depth) {
    clear_list_surface();
    return sceGxmBeginScene(render_context, 0, lists.target, region, NULL, NULL, &lists.surface, depth);
}

// Ends the scene of a case and waits for the GPU. When that fails, the error is printed and the test ends, because the
// scene may still be open and use the surface. So the errors of the lists have to be printed before that
static inline void end_list_scene(const char *name) {
    const int error = sceGxmEndScene(render_context, NULL, NULL);
    if (error != 0) {
        PRINTF(error, "%s: end the scene", name);
        test_exit();
    }
    sceGxmFinish(render_context);
}

// The error of a scene and the colors of the four cells
static inline void print_list_cells(const char *name, int error) {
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
    lists.rings = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                        LIST_PLACES * LIST_RINGS * (LIST_RING + LIST_GAP), &error);
    list_step("allocate the memory of the lists", error);
    lists.vertices = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 4096, &error);
    list_step("allocate the memory of the vertices", error);
    list_step("create the render target", render_create_target(LIST_SURFACE, LIST_SURFACE, &lists.target));
    list_step("set up the surface",
              sceGxmColorSurfaceInit(&lists.surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                     SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                     LIST_SURFACE, LIST_SURFACE, LIST_SURFACE, (void *)lists.pixels));

    // The helpers have registered clear_f themselves already
    const unsigned int size = clear_f_gxp_size;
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
