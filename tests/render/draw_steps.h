// Steps that draw in the three ways there are, with sceGxmDraw, sceGxmDrawInstanced and
// sceGxmDrawPrecomputed, for tests of what a draw needs. Every draw has a cell of 4 by 4 pixels of a
// linear A8B8G8R8 surface that starts with 0. The vertex program has a matrix in its default uniform
// buffer, the fragment program has the color.
// end_steps() ends the scene and prints what each of its draws returned and which color its cell has.
#pragma once

#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <stdlib.h>

#include "render.h"
#include "test.h"

#define STEP_SIZE 128
#define STEP_CELL 4
#define STEP_DRAWS 3
#define STEP_COUNT (STEP_SIZE / STEP_CELL)
#define STEP_DATA_BYTES (64 * 1024)

static const float step_yellow[4] = { 1, 1, 0, 1 }, step_green[4] = { 0, 1, 0, 1 };

static SceGxmVertexProgram *step_vertex_program;
static SceGxmFragmentProgram *step_fragment_program;

static struct {
    SceGxmRenderTarget *target;
    SceGxmColorSurface surface;
    volatile unsigned int *pixels;
    const SceGxmProgramParameter *matrix_parameter, *color_parameter;
    unsigned char *data;
    unsigned int data_used;
    unsigned short *indices;
    // The steps since the last end_steps()
    const char *names[STEP_COUNT];
    int results[STEP_COUNT][STEP_DRAWS];
    int count, printed;
} step;

// Memory for what the GPU reads
static void *step_memory(unsigned int size) {
    unsigned char *const memory = step.data + step.data_used;
    step.data_used += (size + 15) & ~15u;
    if (step.data_used > STEP_DATA_BYTES) {
        PRINT("no memory left", -1);
        test_exit();
    }
    return memory;
}

static int set_step_matrix(void *uniforms) {
    const float matrix[16] = { 2.0f / STEP_SIZE, 0, 0, 0, 0, -2.0f / STEP_SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1 };
    return sceGxmSetUniformDataF(uniforms, step.matrix_parameter, 0, 16, matrix);
}

static int set_step_color(void *uniforms, const float *color) {
    return sceGxmSetUniformDataF(uniforms, step.color_parameter, 0, 4, color);
}

// Reserves the default uniform buffers and fills them, with yellow. They return the error of the reservation.
static int reserve_vertex_uniforms(void) {
    void *uniforms;
    const int result = sceGxmReserveVertexDefaultUniformBuffer(render_context, &uniforms);
    return result < 0 ? result : set_step_matrix(uniforms);
}

static int reserve_fragment_uniforms(void) {
    void *uniforms;
    const int result = sceGxmReserveFragmentDefaultUniformBuffer(render_context, &uniforms);
    return result < 0 ? result : set_step_color(uniforms, step_yellow);
}

// Precomputed states with uniforms of their own, with green
static inline int make_step_states(SceGxmPrecomputedVertexState *vertex, SceGxmPrecomputedFragmentState *fragment) {
    int result = sceGxmPrecomputedVertexStateInit(
        vertex, step_vertex_program, step_memory(sceGxmGetPrecomputedVertexStateSize(step_vertex_program)));
    if (result < 0)
        return result;
    void *uniforms = step_memory(sceGxmProgramGetDefaultUniformBufferSize(texture_v_gxp));
    result = set_step_matrix(uniforms);
    if (result < 0)
        return result;
    sceGxmPrecomputedVertexStateSetDefaultUniformBuffer(vertex, uniforms);
    result = sceGxmPrecomputedFragmentStateInit(
        fragment, step_fragment_program, step_memory(sceGxmGetPrecomputedFragmentStateSize(step_fragment_program)));
    if (result < 0)
        return result;
    uniforms = step_memory(sceGxmProgramGetDefaultUniformBufferSize(clear_f_gxp));
    result = set_step_color(uniforms, step_green);
    sceGxmPrecomputedFragmentStateSetDefaultUniformBuffer(fragment, uniforms);
    return result;
}

static void draw_step(const char *name) {
    if (step.count == STEP_COUNT) {
        PRINT("too many steps", -1);
        test_exit();
    }
    step.names[step.count] = name;
    for (int i = 0; i < STEP_DRAWS; i++) {
        const float left = i * STEP_CELL, top = step.count * STEP_CELL;
        const float right = left + STEP_CELL, bottom = top + STEP_CELL;
        const render_texture_vertex corners[4] = {
            { left, top, 0.5f, 0, 0 },
            { right, top, 0.5f, 0, 0 },
            { left, bottom, 0.5f, 0, 0 },
            { right, bottom, 0.5f, 0, 0 },
        };
        const void *const vertices = sceClibMemcpy(step_memory(sizeof(corners)), corners, sizeof(corners));
        int *const result = &step.results[step.count][i];
        if (i == 2) {
            SceGxmPrecomputedDraw *const draw = step_memory(sizeof(*draw));
            *result = sceGxmPrecomputedDrawInit(draw, step_vertex_program,
                                                step_memory(sceGxmGetPrecomputedDrawSize(step_vertex_program)));
            if (*result == 0)
                *result = sceGxmPrecomputedDrawSetAllVertexStreams(draw, &vertices);
            if (*result < 0)
                continue;
            sceGxmPrecomputedDrawSetParams(draw, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, step.indices,
                                           6);
            *result = sceGxmDrawPrecomputed(render_context, draw);
            continue;
        }
        *result = sceGxmSetVertexStream(render_context, 0, vertices);
        if (*result < 0)
            continue;
        if (i == 0)
            *result
                = sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, step.indices, 6);
        else
            *result = sceGxmDrawInstanced(render_context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16,
                                          step.indices, 6, 6);
    }
    step.count++;
}

static const char *step_color(int column, int row) {
    const volatile unsigned int *const cell = &step.pixels[(row * STEP_SIZE + column) * STEP_CELL];
    for (int y = 0; y < STEP_CELL; y++)
        for (int x = 0; x < STEP_CELL; x++)
            if (cell[y * STEP_SIZE + x] != cell[0])
                return "more than one color";
    return cell[0] == 0 ? "nothing" : cell[0] == 0xFF00FFFF ? "yellow" : cell[0] == 0xFF00FF00 ? "green" : "other";
}

static void begin_steps(const char *scene) {
    PRINTF(render_begin_surface(step.target, NULL, &step.surface, NULL, STEP_SIZE, STEP_SIZE), "%s: begin", scene);
}

static void end_steps(const char *scene) {
    static const char *const draws[STEP_DRAWS] = { "sceGxmDraw", "sceGxmDrawInstanced", "sceGxmDrawPrecomputed" };
    PRINTF(render_end_surface(), "%s: end", scene);
    for (; step.printed < step.count; step.printed++) {
        for (int i = 0; i < STEP_DRAWS; i++) {
            char line[160];
            const int length
                = sceClibSnprintf(line, sizeof(line), "%s, %s: 0x%08X, %s\n", step.names[step.printed], draws[i],
                                  step.results[step.printed][i], step_color(i, step.printed));
            test_output(line, length);
        }
    }
}

static void set_up_steps(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int pixels_error, data_error = 0, program_error = 0;
    step.pixels
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, STEP_SIZE * STEP_SIZE * 4, &pixels_error);
    PRINT("allocate the surface", pixels_error);
    step.data = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, STEP_DATA_BYTES, &data_error);
    PRINT("allocate the memory of the draws", data_error);
    PRINT("create the render target", render_create_target(STEP_SIZE, STEP_SIZE, &step.target));
    // The helpers have registered clear_f themselves already
    const unsigned int size = sceGxmProgramGetSize(clear_f_gxp);
    SceGxmProgram *const shader = malloc(size);
    if (shader != NULL) {
        sceClibMemcpy(shader, clear_f_gxp, size);
        step_fragment_program
            = render_texture_program_from(shader, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &program_error);
    }
    PRINT("make the fragment program", program_error);
    step_vertex_program = render_texture_vertex_program();
    if (step.pixels == NULL || step.data == NULL || step.target == NULL || step_fragment_program == NULL
        || step_vertex_program == NULL) {
        PRINT("something is missing", -1);
        test_exit();
    }
    step.matrix_parameter = sceGxmProgramFindParameterByName(texture_v_gxp, "wvp");
    step.color_parameter = sceGxmProgramFindParameterByName(shader, "uClearColor");
    PRINT("both programs have uniforms", step.matrix_parameter != NULL && step.color_parameter != NULL);
    PRINT("initialize the surface",
          sceGxmColorSurfaceInit(&step.surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, STEP_SIZE,
                                 STEP_SIZE, STEP_SIZE, (void *)step.pixels));
    for (int i = 0; i < STEP_SIZE * STEP_SIZE; i++)
        step.pixels[i] = 0;
    static const unsigned short corners[6] = { 0, 1, 2, 1, 2, 3 };
    step.indices = sceClibMemcpy(step_memory(sizeof(corners)), corners, sizeof(corners));
}
