// Draws with vertex streams that a test sets up itself. The programs are value_v and value_f, which take a position
// with three components and a color with four. The surface is F16F16F16F16, so a pixel holds the color as the vertex
// program got it, also what is below 0 or above 1. It has cells of 4x4 pixels. A draw fills one cell, and all its
// vertices have the same color.
#pragma once

#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define CELL 4
#define CELLS_IN_ROW (SIZE / CELL)
#define DATA_BYTES (1024 * 1024)
// The bytes of position 0, three floats
#define CORNER_STRIDE 12

static SceGxmRenderTarget *target;
static SceGxmColorSurface surface;
static volatile unsigned int (*pixels)[2];
// The first one writes the color as it is, the other one is for render_rect()
static SceGxmFragmentProgram *opaque, *clear;
static const SceGxmProgramParameter *matrix_parameter;
static unsigned short position_register, color_register;
static unsigned char *data;
static unsigned int data_used;
static int draw_error;

static inline void check(int result) {
    if (result < 0 && draw_error == 0)
        draw_error = result;
}

// Memory for vertices or indices. A color that comes from bytes which nothing wrote is easy to see.
static inline void *new_data(unsigned int size) {
    unsigned char *memory = data + data_used;
    data_used += (size + 15) & ~15u;
    if (data_used > DATA_BYTES) {
        PRINT("no vertex memory left", -1);
        test_exit();
    }
    sceClibMemset(memory, 0x5A, size);
    return memory;
}

static inline unsigned short input_register(const char *name) {
    return sceGxmProgramParameterGetResourceIndex(sceGxmProgramFindParameterByName(value_v_gxp, name));
}

static inline void set_up_cells(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SIZE * SIZE * 8, &error);
    PRINT("make the surface memory", error);
    if (pixels == NULL)
        test_exit();
    data = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, DATA_BYTES, &error);
    PRINT("make the vertex memory", error);
    if (data == NULL)
        test_exit();
    PRINT("make the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, SIZE, SIZE, SIZE,
                                 (void *)pixels));
    PRINT("make the render target", render_create_target(SIZE, SIZE, &target));
    opaque = render_value_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("make the fragment program", error);
    clear = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("make the fragment program that clears", error);
    if (opaque == NULL || clear == NULL)
        test_exit();
    matrix_parameter = sceGxmProgramFindParameterByName(value_v_gxp, "wvp");
    position_register = input_register("aPosition");
    color_register = input_register("aColor");
}

// A vertex program with these two attributes and streams
static inline SceGxmVertexProgram *make_program(SceGxmVertexAttribute position, SceGxmVertexAttribute color,
                                                const SceGxmVertexStream *streams, int stream_count) {
    position.regIndex = position_register;
    color.regIndex = color_register;
    const SceGxmVertexAttribute attributes[2] = { position, color };
    int error;
    SceGxmVertexProgram *program = render_value_vertex_program(attributes, 2, streams, stream_count, &error);
    if (program == NULL) {
        PRINT("make a vertex program", error);
        test_exit();
    }
    return program;
}

// A vertex program with positions as three floats in stream 0, and this color attribute in stream 1
static inline SceGxmVertexProgram *make_color_program(unsigned char format, unsigned char components,
                                                      unsigned short offset, unsigned short stride,
                                                      SceGxmIndexSource source) {
    const SceGxmVertexAttribute position = { 0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3, 0 };
    const SceGxmVertexAttribute color = { 1, offset, format, components, 0 };
    const SceGxmVertexStream streams[2] = { { CORNER_STRIDE, SCE_GXM_INDEX_SOURCE_INDEX_16BIT }, { stride, source } };
    return make_program(position, color, streams, 2);
}

// Corner number i of a cell, in the order of a triangle strip
static inline void cell_corner(int cell, int i, float corner[3]) {
    corner[0] = (cell % CELLS_IN_ROW + (i & 1)) * CELL;
    corner[1] = (cell / CELLS_IN_ROW + (i >> 1)) * CELL;
    corner[2] = 0.5f;
}

static inline const void *cell_corners(int cell) {
    float(*corners)[3] = new_data(4 * CORNER_STRIDE);
    for (int i = 0; i < 4; i++)
        cell_corner(cell, i, corners[i]);
    return corners;
}

// Indices 0 to 3, a cell as a triangle strip
static inline const unsigned short *strip_indices(void) {
    static unsigned short *indices;
    if (indices == NULL) {
        indices = new_data(4 * sizeof(*indices));
        for (int i = 0; i < 4; i++)
            indices[i] = i;
    }
    return indices;
}

static inline void begin_cells(void) {
    check(render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE));
    render_rect(clear, 0, 0, SIZE, SIZE, 0.5f, 0);
}

static inline void end_cells(const char *name) {
    const int error = render_end_surface();
    PRINTF(draw_error < 0 ? draw_error : error, "%s: draw", name);
    draw_error = 0;
}

static inline void set_programs(SceGxmVertexProgram *vertex, SceGxmFragmentProgram *fragment) {
    static const float matrix[16] = {
        2.0f / SIZE, 0, 0, 0, 0, -2.0f / SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
    };
    sceGxmSetVertexProgram(render_context, vertex);
    sceGxmSetFragmentProgram(render_context, fragment);
    void *uniforms;
    const int reserved = sceGxmReserveVertexDefaultUniformBuffer(render_context, &uniforms);
    check(reserved);
    if (reserved == 0)
        check(sceGxmSetUniformDataF(uniforms, matrix_parameter, 0, 16, matrix));
}

// Fills a cell with the colors in stream 1
static inline void draw_cell(int cell, SceGxmVertexProgram *program, const void *colors) {
    set_programs(program, opaque);
    check(sceGxmSetVertexStream(render_context, 0, cell_corners(cell)));
    check(sceGxmSetVertexStream(render_context, 1, colors));
    check(sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, strip_indices(), 4));
}

// Red and green (part 0) or blue and alpha (part 1) of a cell, or 0xFFFFFFFF if its pixels are not all the same
static inline unsigned int cell_color(int cell, int part) {
    const unsigned int first = (cell / CELLS_IN_ROW * SIZE + cell % CELLS_IN_ROW) * CELL;
    const unsigned int color = pixels[first][part];
    for (int y = 0; y < CELL; y++)
        for (int x = 0; x < CELL; x++)
            if (pixels[first + y * SIZE + x][part] != color)
                return 0xFFFFFFFFu;
    return color;
}

static inline void print_cell(int cell, const char *name) {
    PRINTF(cell_color(cell, 0), "%s: red and green", name);
    PRINTF(cell_color(cell, 1), "%s: blue and alpha", name);
}
