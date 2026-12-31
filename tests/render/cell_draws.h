// 4096 draws that fill a surface with cells of 4 by 4 pixels, for tests of the memory of a context. All draws have the
// same vertices. The place of a cell comes from the default uniform buffer of the vertex program (64 bytes) and its
// color from the one of the fragment program (16 bytes), so a cell is only right when its draw got its own values.
#pragma once

#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define KIB 0x400
#define CELLS 64
#define CELL_SIZE 4
#define CELL_SURFACE (CELLS * CELL_SIZE)
#define CELL_BACKGROUND 0x11223344u

// The stages with a default uniform buffer
enum { CELL_VERTEX, CELL_FRAGMENT, CELL_STAGES };

// Memory that a context has for default uniform buffers
typedef struct cell_memory {
    const char *start;
    unsigned int size;
} cell_memory;

static struct {
    SceGxmRenderTarget *target;
    SceGxmColorSurface surface;
    volatile unsigned int *pixels;
    SceGxmVertexProgram *vertex_program;
    SceGxmFragmentProgram *fragment_program;
    const SceGxmProgramParameter *place, *color;
    render_color_vertex *vertices;
    unsigned short *indices;
} cells;

static void set_up_cells(void) {
    PRINT_NEEDED(render_init(), "set up rendering");

    int error = 0;
    const unsigned int surface_bytes = CELL_SURFACE * CELL_SURFACE * 4;
    char *const memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, surface_bytes + 4 * KIB, &error);
    PRINT_NEEDED(error, "allocate the surface");
    cells.pixels = (volatile unsigned int *)memory;
    cells.vertices = (render_color_vertex *)(memory + surface_bytes);
    cells.indices = (unsigned short *)(memory + surface_bytes + KIB);
    for (int i = 0; i < 4; i++) {
        cells.vertices[i] = (render_color_vertex){ i & 1, i >> 1, 0.5f, 0xFFFFFFFF };
        cells.indices[i] = i;
    }

    PRINT_NEEDED(render_create_target(CELL_SURFACE, CELL_SURFACE, &cells.target), "create the render target");
    PRINT_NEEDED(sceGxmColorSurfaceInit(&cells.surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                        SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                        CELL_SURFACE, CELL_SURFACE, CELL_SURFACE, memory),
                 "init the color surface");

    SceGxmVertexAttribute attributes[2] = {
        { .streamIndex = 0, .offset = 0, .format = SCE_GXM_ATTRIBUTE_FORMAT_F32, .componentCount = 3 },
        { .streamIndex = 0, .offset = 12, .format = SCE_GXM_ATTRIBUTE_FORMAT_U8N, .componentCount = 4 },
    };
    const SceGxmProgramParameter *const position = sceGxmProgramFindParameterByName(color_v_gxp, "aPosition");
    const SceGxmProgramParameter *const color = sceGxmProgramFindParameterByName(color_v_gxp, "aColor");
    PRINT_NEEDED(position == NULL || color == NULL ? -1 : 0, "find the attributes");
    attributes[0].regIndex = sceGxmProgramParameterGetResourceIndex(position);
    attributes[1].regIndex = sceGxmProgramParameterGetResourceIndex(color);
    const SceGxmVertexStream stream = { sizeof(render_color_vertex), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    cells.vertex_program = render_vertex_program_from(color_v_gxp, attributes, 2, &stream, 1, &error);
    PRINT_NEEDED(error, "make the vertex program");
    cells.fragment_program = render_program_from(clear_f_gxp, color_v_gxp, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                 SCE_GXM_MULTISAMPLE_NONE, &error);
    PRINT_NEEDED(error, "make the fragment program");
    cells.place = sceGxmProgramFindParameterByName(color_v_gxp, "wvp");
    cells.color = sceGxmProgramFindParameterByName(clear_f_gxp, "uClearColor");
    PRINT_NEEDED(cells.place == NULL || cells.color == NULL ? -1 : 0, "find the uniforms");
}

// All cells of a pattern have different colors, and no cell has the same one in another pattern below 4
static unsigned int cell_color(int pattern, int column, int row) {
    return 0xFF000000 | ((column ^ row) + 1) << 16 | (row * 4) << 8 | (column * 4 + pattern);
}

// Sets what the draws need on a context, inside of a scene or a command list
static int set_cell_state(SceGxmContext *context) {
    const float half = CELL_SURFACE / 2.0f;
    render_draw_into(context);
    sceGxmSetViewport(context, half, half, half, -half, 0.0f, 1.0f);
    sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_NONE, 0, 0, CELL_SURFACE - 1, CELL_SURFACE - 1);
    sceGxmSetVertexProgram(context, cells.vertex_program);
    sceGxmSetFragmentProgram(context, cells.fragment_program);
    return sceGxmSetVertexStream(context, 0, cells.vertices);
}

// A reservation that returns 0 has to give a buffer that is completely in the memory of the context, at a multiple of
// 4. A wrong one may be anywhere, so nothing is written to it
static int is_cell_buffer(const void *buffer, unsigned int size, const cell_memory *memory) {
    const unsigned int offset = (unsigned int)buffer - (unsigned int)memory->start;
    return (unsigned int)buffer % 4 == 0 && offset <= memory->size && size <= memory->size - offset;
}

// Draws the unit square to a cell of the surface. memory is what the context has for each stage after a reservation
static int draw_cell(SceGxmContext *context, const cell_memory memory[CELL_STAGES], int pattern, int column, int row) {
    // A row vector is multiplied with it. Row 0 of the surface is at the top, where y is 1
    const float step = 2.0f / CELLS;
    const float place[16] = {
        step, 0, 0, 0, 0, -step, 0, 0, 0, 0, 1, 0, column * step - 1.0f, 1.0f - row * step, 0, 1,
    };
    void *buffer = NULL;
    int error = sceGxmReserveVertexDefaultUniformBuffer(context, &buffer);
    if (error == 0)
        error = is_cell_buffer(buffer, sizeof(place), &memory[CELL_VERTEX])
                    ? sceGxmSetUniformDataF(buffer, cells.place, 0, 16, place)
                    : -1;
    if (error != 0)
        return error;

    const unsigned int color = cell_color(pattern, column, row);
    const float rgba[4] = { (color & 0xFF) / 255.0f, (color >> 8 & 0xFF) / 255.0f, (color >> 16 & 0xFF) / 255.0f, 1 };
    buffer = NULL;
    error = sceGxmReserveFragmentDefaultUniformBuffer(context, &buffer);
    if (error == 0)
        error = is_cell_buffer(buffer, sizeof(rgba), &memory[CELL_FRAGMENT])
                    ? sceGxmSetUniformDataF(buffer, cells.color, 0, 4, rgba)
                    : -1;
    if (error != 0)
        return error;
    return sceGxmDraw(context, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, cells.indices, 4);
}

static void clear_cells(void) {
    for (int i = 0; i < CELL_SURFACE * CELL_SURFACE; i++)
        cells.pixels[i] = CELL_BACKGROUND;
}

static int begin_cell_scene(SceGxmContext *context) {
    return sceGxmBeginScene(context, 0, cells.target, NULL, NULL, NULL, &cells.surface, NULL);
}

// Ends a scene of a case. When that fails, the test ends with the error that the case had so far, because the scene may
// still be open and use the surface
static void end_cell_scene(const char *name, SceGxmContext *context, int error) {
    const int ended = sceGxmEndScene(context, NULL, NULL);
    if (ended == 0)
        return;
    PRINTF(error, "%s: first error", name);
    PRINTF(ended, "%s: end the scene", name);
    test_exit();
}

// The first error of a case, the number of cells where all pixels were drawn, and of the ones with the right color. The
// GPU has to be done with the surface
static void print_cells(const char *name, int pattern, int error) {
    PRINTF(error, "%s: first error", name);
    int drawn = 0, right = 0;
    for (int cell = 0; cell < CELLS * CELLS; cell++) {
        const int column = cell % CELLS, row = cell / CELLS;
        int drawn_pixels = 0, right_pixels = 0;
        for (int i = 0; i < CELL_SIZE * CELL_SIZE; i++) {
            const int x = column * CELL_SIZE + i % CELL_SIZE, y = row * CELL_SIZE + i / CELL_SIZE;
            const unsigned int pixel = cells.pixels[y * CELL_SURFACE + x];
            drawn_pixels += pixel != CELL_BACKGROUND;
            right_pixels += pixel == cell_color(pattern, column, row);
        }
        drawn += drawn_pixels == CELL_SIZE * CELL_SIZE;
        right += right_pixels == CELL_SIZE * CELL_SIZE;
    }
    PRINTF(drawn, "%s: cells that were drawn", name);
    PRINTF(right, "%s: cells with their color", name);
}
