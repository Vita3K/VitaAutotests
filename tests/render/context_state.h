// Draws that show which of two settings of a state they have, for tests of what changes the state of a context.
//
// The color surface is linear A8B8G8R8 and the depth stencil surface tiled S8D24, both with 64 by 64 pixels. Everything
// is drawn in the first tile, which has four cells of 16 by 16 pixels. Each draw fills one of them with two rectangles
// of 4 by 10 pixels, the left one faces the front and the right one faces the back. All cells have the same vertices,
// only the indices tell them apart, so nothing of the context changes with the cell.
//
// The first two draws of a state, with the first and the second setting, give two pictures of a cell, with its color,
// depth and stencil. All other draws are printed as the letter of the picture that they look like: A, B, - when nothing
// is there, or a question mark. The five scenes of a state are:
// 1. a draw with the first setting, one with the second one, one after sceGxmMidSceneFlush(), and one with the first
//    setting again: ABBA
// 2. the immediate context has the first setting, a deferred context the second one. A draw, a list that sets
//    everything, a draw, and a list that sets nothing: ABAB when contexts and lists keep their state
// 3. the next scene, where nothing is set. A draw, a list with two draws, and a draw: ABAB too
// 4. and 5. the same with the settings swapped: BABA and BABA. When sceGxmBeginScene() sets the state back to the first
//    setting, scene 5 is AAAA
// Before them a line has the rectangles that the first setting draws, front and back or a - for one that is missing,
// and what the second setting changes in the left and in the right one: c for the color, d for the depth and s for the
// stencil.
#pragma once

#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <stddef.h>
#include <stdlib.h>

#include "render.h"
#include "test.h"

#define STATE_SURFACE 64
#define STATE_TILE 32
#define STATE_CELL 16
#define STATE_CELLS 4
#define STATE_INDICES 12
#define STATE_RING (16 * 1024)
// Depth 1 and stencil 0, what a scene starts with. The memory starts with it too, so it doesn't matter whether pixels
// that nothing was drawn to are stored
#define STATE_EMPTY_DEPTH 0x00FFFFFFu

int sceGxmSetDeferredContextVdmBuffer(SceGxmContext *context, void *mem, unsigned int size);
int sceGxmSetDeferredContextVertexBuffer(SceGxmContext *context, void *mem, unsigned int size);
int sceGxmSetDeferredContextFragmentBuffer(SceGxmContext *context, void *mem, unsigned int size);

enum { FRONT, BACK };

struct context_state {
    const char *name;
    // Makes the first or the second setting. side is FRONT or BACK, for states that both sides have
    void (*set)(SceGxmContext *context, int side, int second);
    int side;
    SceGxmTwoSidedMode two_sided;
    // Sets what both settings need, or NULL
    void (*prepare)(SceGxmContext *context);
};

struct state_position {
    float first[3], second[3];
};

struct state_texcoord {
    float u, v;
};

struct state_picture {
    unsigned int color[STATE_CELL][STATE_CELL];
    unsigned int depth[STATE_CELL][STATE_CELL];
};

static struct {
    SceGxmRenderTarget *target;
    SceGxmColorSurface color_surface;
    SceGxmDepthStencilSurface depth_surface;
    volatile unsigned int *color, *depth;
    SceGxmContext *deferred;
    char *rings;
    unsigned short *indices;
    // The two settings of everything that a draw uses. The second vertex program takes the second positions
    struct state_position *positions[2];
    struct state_texcoord *texcoords[2];
    void *matrices[2], *colors[2];
    SceGxmTexture textures[2];
    SceGxmVertexProgram *vertex_programs[2];
    // The first one has a texture, the second one a color in its default uniforms
    SceGxmFragmentProgram *fragment_programs[2];
    int error;
} state;

static void state_note(int error) {
    if (state.error == 0)
        state.error = error;
}

// Prints the result of a step that everything after it needs. The test ends when it fails
static void state_step(const char *name, int error) {
    PRINT(name, error);
    if (error < 0)
        test_exit();
}

static void *state_memory(unsigned int size) {
    void *memory = render_texture_memory(size);
    if (memory == NULL)
        state_step("get memory", -1);
    return memory;
}

// The helpers have registered the shaders themselves already, so each program needs a copy
static const SceGxmProgram *state_copy_shader(const SceGxmProgram *shader) {
    const unsigned int size = sceGxmProgramGetSize(shader);
    SceGxmProgram *const copy = malloc(size);
    if (copy == NULL)
        state_step("copy a shader", -1);
    sceClibMemcpy(copy, shader, size);
    return copy;
}

// Reads the first or the second position from stream 0 and the texture coordinates from stream 1
static SceGxmVertexProgram *state_vertex_program(int second, int *error) {
    const SceGxmProgram *const shader = state_copy_shader(texture_v_gxp);
    const SceGxmProgramParameter *const position = sceGxmProgramFindParameterByName(shader, "aPosition");
    const SceGxmProgramParameter *const texcoord = sceGxmProgramFindParameterByName(shader, "aTexcoord");
    if (position == NULL || texcoord == NULL)
        state_step("find the attributes", -1);
    const SceGxmVertexAttribute attributes[2] = {
        { .streamIndex = 0,
          .offset = second ? offsetof(struct state_position, second) : 0,
          .format = SCE_GXM_ATTRIBUTE_FORMAT_F32,
          .componentCount = 3,
          .regIndex = sceGxmProgramParameterGetResourceIndex(position) },
        { .streamIndex = 1,
          .format = SCE_GXM_ATTRIBUTE_FORMAT_F32,
          .componentCount = 2,
          .regIndex = sceGxmProgramParameterGetResourceIndex(texcoord) },
    };
    const SceGxmVertexStream streams[2] = {
        { .stride = sizeof(struct state_position), .indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT },
        { .stride = sizeof(struct state_texcoord), .indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT },
    };
    return render_vertex_program_from(shader, attributes, 2, streams, 2, error);
}

// The second positions are one pixel further to the right, the second stream is two pixels further down
static void state_make_vertices(void) {
    static const float x[4] = { 2, 6, 10, 14 }, y[2] = { 2, 12 };
    static const unsigned short rectangles[STATE_INDICES] = { 0, 1, 2, 2, 1, 3, 4, 6, 5, 5, 6, 7 };
    for (int i = 0; i < STATE_CELLS * 8; i++) {
        const int cell = i / 8, corner = i % 8;
        const float left = cell % 2 * STATE_CELL + x[corner / 4 * 2 + corner % 2];
        const float top = cell / 2 * STATE_CELL + y[corner / 2 % 2];
        for (int second = 0; second < 2; second++) {
            const struct state_position position
                = { { left, top + second * 2, 0 }, { left + 1, top + second * 2, 0 } };
            const struct state_texcoord texcoord = { (1.5f + second * 4) / 8, (1.5f + second * 4) / 8 };
            state.positions[second][i] = position;
            state.texcoords[second][i] = texcoord;
        }
    }
    for (int i = 0; i < STATE_CELLS * STATE_INDICES; i++)
        state.indices[i] = i / STATE_INDICES * 8 + rectangles[i % STATE_INDICES];
}

// The second matrix moves everything by one pixel to the right and one down
static void state_make_uniforms(int second, const SceGxmProgram *color_shader) {
    const float scale = 2.0f / STATE_SURFACE;
    const float matrix[16]
        = { scale, 0, 0, 0, 0, -scale, 0, 0, 0, 0, 1, 0, second * scale - 1, 1 - second * scale, 0, 1 };
    const float color[4] = { !second, 1, second, 1 };
    const SceGxmProgramParameter *const matrix_parameter = sceGxmProgramFindParameterByName(texture_v_gxp, "wvp");
    const SceGxmProgramParameter *const color_parameter
        = sceGxmProgramFindParameterByName(color_shader, "uClearColor");
    if (matrix_parameter == NULL || color_parameter == NULL)
        state_step("find the uniforms", -1);
    state.matrices[second] = state_memory(sceGxmProgramGetDefaultUniformBufferSize(texture_v_gxp));
    state.colors[second] = state_memory(sceGxmProgramGetDefaultUniformBufferSize(color_shader));
    state_note(sceGxmSetUniformDataF(state.matrices[second], matrix_parameter, 0, 16, matrix));
    state_note(sceGxmSetUniformDataF(state.colors[second], color_parameter, 0, 4, color));
}

// Four colors, for both texture coordinates in both textures
static void state_make_texture(int second) {
    unsigned int *const texels = state_memory(8 * 8 * 4);
    for (int i = 0; i < 8 * 8; i++)
        texels[i] = 0xFF404040;
    texels[1 * 8 + 1] = second ? 0xFFFF0000 : 0xFF0000FF;
    texels[5 * 8 + 5] = second ? 0xFFFF00FF : 0xFF00FF00;
    state_note(
        sceGxmTextureInitLinear(&state.textures[second], texels, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 8, 8, 0));
}

static void *state_no_memory(void *args, SceSize requested, SceSize *size) {
    (void)args;
    (void)requested;
    *size = 0;
    return NULL;
}

static void state_make_deferred_context(void) {
    static char host_memory[SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE] __attribute__((aligned(16)));
    // The lists get their memory before they are recorded, so these only run when a list runs out
    const SceGxmDeferredContextParams params = {
        .hostMem = host_memory,
        .hostMemSize = sizeof(host_memory),
        .vdmCallback = state_no_memory,
        .vertexCallback = state_no_memory,
        .fragmentCallback = state_no_memory,
    };
    state.rings = state_memory(3 * STATE_RING);
    state_step("create the deferred context", sceGxmCreateDeferredContext(&params, &state.deferred));
}

static void set_up_states(void) {
    int error;
    state_step("set up rendering", render_init());
    state.color = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, STATE_SURFACE * STATE_SURFACE * 4,
                                        &error);
    state_step("allocate the color surface", error);
    state.depth = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, STATE_SURFACE * STATE_SURFACE * 4,
                                        &error);
    state_step("allocate the depth stencil surface", error);
    state_step("create the render target", render_create_target(STATE_SURFACE, STATE_SURFACE, &state.target));
    state_step("set up the color surface",
               sceGxmColorSurfaceInit(&state.color_surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                                      SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                      SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, STATE_SURFACE, STATE_SURFACE, STATE_SURFACE,
                                      (void *)state.color));
    state_step("set up the depth stencil surface",
               sceGxmDepthStencilSurfaceInit(&state.depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                             SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, STATE_SURFACE, (void *)state.depth,
                                             NULL));
    sceGxmDepthStencilSurfaceSetForceStoreMode(&state.depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    for (int i = 0; i < 2; i++) {
        state.vertex_programs[i] = state_vertex_program(i, &error);
        state_step(i ? "make the second vertex program" : "make the first vertex program", error);
    }
    state.fragment_programs[0] = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    state_step("make the program with a texture", error);
    const SceGxmProgram *const color_shader = state_copy_shader(clear_f_gxp);
    state.fragment_programs[1]
        = render_texture_program_from(color_shader, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    state_step("make the program with a color", error);

    state.indices = state_memory(STATE_CELLS * STATE_INDICES * sizeof(*state.indices));
    for (int i = 0; i < 2; i++) {
        state.positions[i] = state_memory(STATE_CELLS * 8 * sizeof(struct state_position));
        state.texcoords[i] = state_memory(STATE_CELLS * 8 * sizeof(struct state_texcoord));
        state_make_uniforms(i, color_shader);
        state_make_texture(i);
    }
    state_make_vertices();
    state_step("make the uniforms and textures", state.error);
    state_make_deferred_context();
}

static void state_set_stencil(SceGxmContext *context, int side, SceGxmStencilFunc func, SceGxmStencilOp op,
                              unsigned int compare_mask, unsigned int write_mask) {
    if (side == FRONT)
        sceGxmSetFrontStencilFunc(context, func, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, op, compare_mask,
                                  write_mask);
    else
        sceGxmSetBackStencilFunc(context, func, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, op, compare_mask,
                                 write_mask);
}

static void state_set_stencil_ref(SceGxmContext *context, int side, unsigned int ref) {
    if (side == FRONT)
        sceGxmSetFrontStencilRef(context, ref);
    else
        sceGxmSetBackStencilRef(context, ref);
}

static void state_depth_function(SceGxmContext *context, int side, int second) {
    const SceGxmDepthFunc func = second ? SCE_GXM_DEPTH_FUNC_GREATER : SCE_GXM_DEPTH_FUNC_LESS;
    if (side == FRONT)
        sceGxmSetFrontDepthFunc(context, func);
    else
        sceGxmSetBackDepthFunc(context, func);
}

static void state_depth_write(SceGxmContext *context, int side, int second) {
    const SceGxmDepthWriteMode mode = second ? SCE_GXM_DEPTH_WRITE_DISABLED : SCE_GXM_DEPTH_WRITE_ENABLED;
    if (side == FRONT)
        sceGxmSetFrontDepthWriteEnable(context, mode);
    else
        sceGxmSetBackDepthWriteEnable(context, mode);
}

static void state_depth_bias(SceGxmContext *context, int side, int second) {
    if (side == FRONT)
        sceGxmSetFrontDepthBias(context, 0, second ? 15 : 0);
    else
        sceGxmSetBackDepthBias(context, 0, second ? 15 : 0);
}

static void state_polygon_mode(SceGxmContext *context, int side, int second) {
    const SceGxmPolygonMode mode = second ? SCE_GXM_POLYGON_MODE_TRIANGLE_LINE : SCE_GXM_POLYGON_MODE_TRIANGLE_FILL;
    if (side == FRONT)
        sceGxmSetFrontPolygonMode(context, mode);
    else
        sceGxmSetBackPolygonMode(context, mode);
}

static void state_line_width(SceGxmContext *context, int side, int second) {
    if (side == FRONT)
        sceGxmSetFrontPointLineWidth(context, second ? 3 : 1);
    else
        sceGxmSetBackPointLineWidth(context, second ? 3 : 1);
}

static void state_fragment_program_enable(SceGxmContext *context, int side, int second) {
    const SceGxmFragmentProgramMode mode
        = second ? SCE_GXM_FRAGMENT_PROGRAM_DISABLED : SCE_GXM_FRAGMENT_PROGRAM_ENABLED;
    if (side == FRONT)
        sceGxmSetFrontFragmentProgramEnable(context, mode);
    else
        sceGxmSetBackFragmentProgramEnable(context, mode);
}

static inline void state_lines(SceGxmContext *context) {
    state_polygon_mode(context, FRONT, 1);
    state_polygon_mode(context, BACK, 1);
}

static inline void state_replace_stencil(SceGxmContext *context) {
    for (int side = FRONT; side <= BACK; side++) {
        state_set_stencil(context, side, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
        state_set_stencil_ref(context, side, 0xFF);
    }
}

// The stencil starts with 0
static inline void state_compare_with_one(SceGxmContext *context) {
    state_set_stencil_ref(context, FRONT, 1);
    state_set_stencil_ref(context, BACK, 1);
}

static inline void state_stencil_function(SceGxmContext *context, int side, int second) {
    state_set_stencil(context, side, second ? SCE_GXM_STENCIL_FUNC_NEVER : SCE_GXM_STENCIL_FUNC_ALWAYS,
                      SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
}

static inline void state_stencil_operation(SceGxmContext *context, int side, int second) {
    state_set_stencil(context, side, SCE_GXM_STENCIL_FUNC_ALWAYS,
                      second ? SCE_GXM_STENCIL_OP_INVERT : SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
}

static inline void state_stencil_ref(SceGxmContext *context, int side, int second) {
    state_set_stencil_ref(context, side, second ? 0x35 : 0xFF);
}

static inline void state_stencil_compare_mask(SceGxmContext *context, int side, int second) {
    state_set_stencil(context, side, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP, second ? 0xFE : 0xFF, 0xFF);
}

static inline void state_stencil_write_mask(SceGxmContext *context, int side, int second) {
    state_set_stencil(context, side, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE, 0xFF,
                      second ? 0x0F : 0xFF);
}

// Sets everything that a draw uses, so that nothing is left from the state before
static void state_prepare(SceGxmContext *context, const struct context_state *tested) {
    sceGxmSetDefaultRegionClipAndViewport(context, STATE_SURFACE - 1, STATE_SURFACE - 1);
    sceGxmSetViewportEnable(context, SCE_GXM_VIEWPORT_ENABLED);
    sceGxmSetCullMode(context, SCE_GXM_CULL_NONE);
    sceGxmSetTwoSidedEnable(context, tested->two_sided);
    for (int side = FRONT; side <= BACK; side++) {
        state_depth_function(context, side, 0);
        state_depth_write(context, side, 0);
        state_depth_bias(context, side, 0);
        state_polygon_mode(context, side, 0);
        state_line_width(context, side, 0);
        state_fragment_program_enable(context, side, 0);
        state_set_stencil(context, side, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
        state_set_stencil_ref(context, side, 0);
    }
    sceGxmSetPrecomputedVertexState(context, NULL);
    sceGxmSetPrecomputedFragmentState(context, NULL);
    sceGxmSetVertexProgram(context, state.vertex_programs[0]);
    sceGxmSetFragmentProgram(context, state.fragment_programs[0]);
    state_note(sceGxmSetVertexDefaultUniformBuffer(context, state.matrices[0]));
    state_note(sceGxmSetFragmentDefaultUniformBuffer(context, state.colors[0]));
    state_note(sceGxmSetVertexStream(context, 0, state.positions[0]));
    state_note(sceGxmSetVertexStream(context, 1, state.texcoords[0]));
    state_note(sceGxmSetFragmentTexture(context, 0, &state.textures[0]));
    if (tested->prepare != NULL)
        tested->prepare(context);
}

static void state_draw(SceGxmContext *context, int cell) {
    state_note(sceGxmDraw(context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16,
                          state.indices + cell * STATE_INDICES, STATE_INDICES));
}

static int state_begin_scene(void) {
    for (int i = 0; i < STATE_SURFACE * STATE_SURFACE; i++) {
        state.color[i] = 0;
        state.depth[i] = STATE_EMPTY_DEPTH;
    }
    const int error = sceGxmBeginScene(render_context, 0, state.target, NULL, NULL, NULL, &state.color_surface,
                                       &state.depth_surface);
    state_note(error);
    return error == 0;
}

static void state_end_scene(void) {
    state_note(sceGxmEndScene(render_context, NULL, NULL));
    sceGxmFinish(render_context);
}

static void state_read_cell(int cell, struct state_picture *picture) {
    const int left = cell % 2 * STATE_CELL, top = cell / 2 * STATE_CELL;
    for (int y = 0; y < STATE_CELL; y++) {
        for (int x = 0; x < STATE_CELL; x++) {
            picture->color[y][x] = state.color[(top + y) * STATE_SURFACE + left + x];
            picture->depth[y][x] = state.depth[(top + y) * STATE_TILE + left + x];
        }
    }
}

static char state_letter(int cell, const struct state_picture pictures[2]) {
    struct state_picture picture;
    state_read_cell(cell, &picture);
    for (int i = 0; i < 2; i++)
        if (sceClibMemcmp(&picture, &pictures[i], sizeof(picture)) == 0)
            return 'A' + i;
    for (int y = 0; y < STATE_CELL; y++)
        for (int x = 0; x < STATE_CELL; x++)
            if (picture.color[y][x] != 0 || picture.depth[y][x] != STATE_EMPTY_DEPTH)
                return '?';
    return '-';
}

// The four letters of a scene, and a plus when something was drawn outside of the first tile
static char *state_add_letters(char *text, const struct state_picture pictures[2]) {
    *text++ = ' ';
    for (int cell = 0; cell < STATE_CELLS; cell++)
        *text++ = state_letter(cell, pictures);
    for (int i = 0; i < STATE_SURFACE * STATE_SURFACE; i++) {
        const int color_outside = i % STATE_SURFACE >= STATE_TILE || i / STATE_SURFACE >= STATE_TILE;
        const int depth_outside = i >= STATE_TILE * STATE_TILE;
        if ((color_outside && state.color[i] != 0) || (depth_outside && state.depth[i] != STATE_EMPTY_DEPTH)) {
            *text++ = '+';
            break;
        }
    }
    return text;
}

// Whether the left or the right half of a picture has a rectangle
static int state_is_drawn(const struct state_picture *picture, int side) {
    for (int y = 0; y < STATE_CELL; y++)
        for (int x = side * STATE_CELL / 2; x < (side + 1) * STATE_CELL / 2; x++)
            if (picture->color[y][x] != 0)
                return 1;
    return 0;
}

// What is different in the left or the right half of the two pictures
static void state_compare(const struct state_picture pictures[2], int side, char parts[4]) {
    parts[0] = parts[1] = parts[2] = '-';
    parts[3] = '\0';
    for (int y = 0; y < STATE_CELL; y++) {
        for (int x = side * STATE_CELL / 2; x < (side + 1) * STATE_CELL / 2; x++) {
            const unsigned int depth = pictures[0].depth[y][x] ^ pictures[1].depth[y][x];
            if (pictures[0].color[y][x] != pictures[1].color[y][x])
                parts[0] = 'c';
            if ((depth & 0x00FFFFFF) != 0)
                parts[1] = 'd';
            if ((depth & 0xFF000000) != 0)
                parts[2] = 's';
        }
    }
}

// Scene 1, which gives the two pictures
static char *state_run_changes(const struct context_state *tested, struct state_picture pictures[2], char *text) {
    if (!state_begin_scene())
        return text;
    state_prepare(render_context, tested);
    tested->set(render_context, tested->side, 0);
    state_draw(render_context, 0);
    tested->set(render_context, tested->side, 1);
    state_draw(render_context, 1);
    state_note(sceGxmMidSceneFlush(render_context, 0, NULL, NULL));
    state_draw(render_context, 2);
    tested->set(render_context, tested->side, 0);
    state_draw(render_context, 3);
    state_end_scene();
    state_read_cell(0, &pictures[0]);
    state_read_cell(1, &pictures[1]);
    return state_add_letters(text, pictures);
}

static void state_record_lists(const struct context_state *tested, int second, SceGxmCommandList lists[3]) {
    state_note(sceGxmSetDeferredContextVdmBuffer(state.deferred, state.rings, STATE_RING));
    state_note(sceGxmSetDeferredContextVertexBuffer(state.deferred, state.rings + STATE_RING, STATE_RING));
    state_note(sceGxmSetDeferredContextFragmentBuffer(state.deferred, state.rings + 2 * STATE_RING, STATE_RING));
    for (int i = 0; i < 3; i++) {
        state_note(sceGxmBeginCommandList(state.deferred));
        if (i == 0) {
            state_prepare(state.deferred, tested);
            tested->set(state.deferred, tested->side, second);
        }
        if (i != 1)
            state_draw(state.deferred, 1);
        if (i != 0)
            state_draw(state.deferred, 3);
        state_note(sceGxmEndCommandList(state.deferred, &lists[i]));
    }
}

// Scenes 2 and 3 with second 0, or 4 and 5 with second 1. They end at the first error, so that no list is executed that
// couldn't be recorded
static char *state_run_lists(const struct context_state *tested, int second, const struct state_picture pictures[2],
                             char *text) {
    static SceGxmCommandList lists[3];
    state_record_lists(tested, !second, lists);
    if (state.error != 0 || !state_begin_scene())
        return text;
    state_prepare(render_context, tested);
    tested->set(render_context, tested->side, second);
    state_draw(render_context, 0);
    state_note(sceGxmExecuteCommandList(render_context, &lists[0]));
    state_draw(render_context, 2);
    state_note(sceGxmExecuteCommandList(render_context, &lists[1]));
    state_end_scene();
    text = state_add_letters(text, pictures);

    if (state.error != 0 || !state_begin_scene())
        return text;
    state_draw(render_context, 0);
    state_note(sceGxmExecuteCommandList(render_context, &lists[2]));
    state_draw(render_context, 2);
    state_end_scene();
    return state_add_letters(text, pictures);
}

static void run_states(const struct context_state *states, int count) {
    for (int i = 0; i < count; i++) {
        static struct state_picture pictures[2];
        char letters[64], front[4], back[4], line[160];
        sceClibMemset(pictures, 0, sizeof(pictures));
        state.error = 0;
        char *end = state_run_changes(&states[i], pictures, letters);
        end = state_run_lists(&states[i], 0, pictures, end);
        end = state_run_lists(&states[i], 1, pictures, end);
        *end = '\0';
        state_compare(pictures, FRONT, front);
        state_compare(pictures, BACK, back);
        const int length = sceClibSnprintf(line, sizeof(line), "%s: 0x%08X, A %s %s, B %s %s,%s\n", states[i].name,
                                           state.error, state_is_drawn(&pictures[0], FRONT) ? "front" : "-",
                                           state_is_drawn(&pictures[0], BACK) ? "back" : "-", front, back, letters);
        test_output(line, length);
    }
}
