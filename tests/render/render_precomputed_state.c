// Checks what draws use while a precomputed vertex or fragment state is set: the default uniform buffer and the
// textures of the state instead of the ones of the context, for every kind of draw, until the context gets NULL.
// The surface is linear A8B8G8R8 with 64 by 64 pixels and starts with 0 in each scene. Each draw fills a cell of 4 by 4
// pixels in a row of its own. The matrix of the context puts it in the first column, the matrices of the states put it
// in other ones. The context has a red texture, the states have a green or a blue one. A second program has no texture,
// its color is in its default uniform buffer, yellow in the one of the context and blue in the one of a state.
// A draw is printed as the letters of the first four cells of its row: R, G, B and Y for these colors, a dot when
// nothing was drawn, and a question mark for anything else.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <stdlib.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define CELL 4
#define ROWS (SIZE / CELL)
#define COLUMNS 4
#define DATA_BYTES (64 * 1024)

#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u
#define YELLOW 0xFF00FFFFu

typedef enum draw_kind {
    DRAW,
    INSTANCED,
    PRECOMPUTED,
} draw_kind;

static SceGxmRenderTarget *target;
static SceGxmColorSurface surface;
static volatile unsigned int *pixels;
static SceGxmVertexProgram *vertex_program;
static SceGxmFragmentProgram *texture_program, *color_program;
static const SceGxmProgramParameter *matrix_parameter, *color_parameter;
static SceGxmTexture red, green, blue;
static unsigned char *data;
static unsigned int data_used;
static int draw_error;

// The draws of the scene, one for each row
static const char *names[ROWS];
static int row;
static const render_texture_vertex *vertices[ROWS];
static SceGxmPrecomputedDraw draws[ROWS];
static unsigned short *indices;

static void check(int result) {
    if (result < 0 && draw_error == 0)
        draw_error = result;
}

static void *new_data(unsigned int size) {
    unsigned char *memory = data + data_used;
    data_used += (size + 15) & ~15u;
    if (data_used > DATA_BYTES) {
        PRINT("no memory left", -1);
        test_exit();
    }
    return memory;
}

static void set_matrix(void *uniforms, int column) {
    const float matrix[16] = {
        2.0f / SIZE, 0, 0, 0, 0, -2.0f / SIZE, 0, 0, 0, 0, 1, 0, 2.0f * CELL * column / SIZE - 1, 1, 0, 1,
    };
    check(sceGxmSetUniformDataF(uniforms, matrix_parameter, 0, 16, matrix));
}

static void set_color(void *uniforms, unsigned int color) {
    const float rgba[4] = { color & 1, color >> 8 & 1, color >> 16 & 1, 1 };
    check(sceGxmSetUniformDataF(uniforms, color_parameter, 0, 4, rgba));
}

static void make_texture(SceGxmTexture *texture, unsigned int color) {
    unsigned int *texels = render_texture_memory(8 * 8 * 4);
    for (int i = 0; i < 8 * 8; i++)
        texels[i] = color;
    check(sceGxmTextureInitLinear(texture, texels, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, 8, 8, 0));
}

static void *new_matrix(int column) {
    void *uniforms = new_data(sceGxmProgramGetDefaultUniformBufferSize(texture_v_gxp));
    set_matrix(uniforms, column);
    return uniforms;
}

// A state that puts a draw in column
static void make_vertex_state(SceGxmPrecomputedVertexState *state, int column) {
    check(sceGxmPrecomputedVertexStateInit(state, vertex_program,
                                           new_data(sceGxmGetPrecomputedVertexStateSize(vertex_program))));
    sceGxmPrecomputedVertexStateSetDefaultUniformBuffer(state, new_matrix(column));
}

static void init_fragment_state(SceGxmPrecomputedFragmentState *state, SceGxmFragmentProgram *program) {
    check(sceGxmPrecomputedFragmentStateInit(state, program,
                                             new_data(sceGxmGetPrecomputedFragmentStateSize(program))));
}

static void set_up(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SIZE * SIZE * 4, &error);
    PRINT("make the surface memory", error);
    if (pixels == NULL)
        test_exit();
    data = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, DATA_BYTES, &error);
    PRINT("make the memory of the states and draws", error);
    if (data == NULL)
        test_exit();
    PRINT("make the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE,
                                 (void *)pixels));
    PRINT("make the render target", render_create_target(SIZE, SIZE, &target));

    vertex_program = render_texture_vertex_program();
    texture_program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("make the program with a texture", error);
    // The helpers have registered clear_f itself already
    const unsigned int size = sceGxmProgramGetSize(clear_f_gxp);
    SceGxmProgram *copy = malloc(size);
    sceClibMemcpy(copy, clear_f_gxp, size);
    color_program = render_texture_program_from(copy, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("make the program with a color", error);
    if (texture_program == NULL || color_program == NULL)
        test_exit();
    matrix_parameter = sceGxmProgramFindParameterByName(texture_v_gxp, "wvp");
    color_parameter = sceGxmProgramFindParameterByName(copy, "uClearColor");
    make_texture(&red, RED);
    make_texture(&green, GREEN);
    make_texture(&blue, BLUE);

    static const unsigned short corners[6] = { 0, 1, 2, 1, 2, 3 };
    indices = new_data(sizeof(corners));
    sceClibMemcpy(indices, corners, sizeof(corners));
    for (int i = 0; i < ROWS; i++) {
        const float top = i * CELL;
        const render_texture_vertex quad[4] = {
            { 0, top, 0.5f, 0.5f, 0.5f },
            { CELL, top, 0.5f, 0.5f, 0.5f },
            { 0, top + CELL, 0.5f, 0.5f, 0.5f },
            { CELL, top + CELL, 0.5f, 0.5f, 0.5f },
        };
        vertices[i] = sceClibMemcpy(new_data(sizeof(quad)), quad, sizeof(quad));
        const void *const streams[1] = { vertices[i] };
        check(sceGxmPrecomputedDrawInit(&draws[i], vertex_program,
                                        new_data(sceGxmGetPrecomputedDrawSize(vertex_program))));
        check(sceGxmPrecomputedDrawSetAllVertexStreams(&draws[i], streams));
        sceGxmPrecomputedDrawSetParams(&draws[i], SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, 6);
    }
    PRINT("make the textures and draws", draw_error);
    draw_error = 0;
}

static void begin(SceGxmFragmentProgram *program) {
    for (int i = 0; i < SIZE * SIZE; i++)
        pixels[i] = 0;
    row = 0;
    check(render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE));
    sceGxmSetVertexProgram(render_context, vertex_program);
    sceGxmSetFragmentProgram(render_context, program);
}

// What the draws without a state use: the first column, red and yellow
static void set_context(SceGxmFragmentProgram *program) {
    void *uniforms;
    int result = sceGxmReserveVertexDefaultUniformBuffer(render_context, &uniforms);
    check(result);
    if (result == 0)
        set_matrix(uniforms, 0);
    if (program == texture_program) {
        check(sceGxmSetFragmentTexture(render_context, 0, &red));
        return;
    }
    result = sceGxmReserveFragmentDefaultUniformBuffer(render_context, &uniforms);
    check(result);
    if (result == 0)
        set_color(uniforms, YELLOW);
}

static void draw(draw_kind kind, const char *name) {
    names[row] = name;
    if (kind == PRECOMPUTED) {
        check(sceGxmDrawPrecomputed(render_context, &draws[row]));
    } else {
        check(sceGxmSetVertexStream(render_context, 0, vertices[row]));
        if (kind == DRAW)
            check(sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, 6));
        else
            check(sceGxmDrawInstanced(render_context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices,
                                      12, 6));
    }
    row++;
}

static char cell_letter(int column, int cell_row) {
    const volatile unsigned int *cell = pixels + (cell_row * SIZE + column) * CELL;
    for (int y = 0; y < CELL; y++)
        for (int x = 0; x < CELL; x++)
            if (cell[y * SIZE + x] != cell[0])
                return '?';
    switch (cell[0]) {
    case 0:
        return '.';
    case RED:
        return 'R';
    case GREEN:
        return 'G';
    case BLUE:
        return 'B';
    case YELLOW:
        return 'Y';
    default:
        return '?';
    }
}

static void end(const char *scene) {
    const int result = render_end_surface();
    PRINTF(draw_error < 0 ? draw_error : result, "%s", scene);
    draw_error = 0;
    for (int i = 0; i < row; i++) {
        char letters[COLUMNS + 1] = { 0 };
        for (int column = 0; column < COLUMNS; column++)
            letters[column] = cell_letter(column, i);
        char line[160];
        test_output(line, sceClibSnprintf(line, sizeof(line), "%s, %s: %s\n", scene, names[i], letters));
    }
}

// The same draws without a state, with it, and without it again
static void draw_with_state(SceGxmFragmentProgram *program, const SceGxmPrecomputedVertexState *vertex,
                            const SceGxmPrecomputedFragmentState *fragment, const char *scene) {
    begin(program);
    set_context(program);
    draw(DRAW, "no state");
    if (vertex != NULL)
        sceGxmSetPrecomputedVertexState(render_context, vertex);
    if (fragment != NULL)
        sceGxmSetPrecomputedFragmentState(render_context, fragment);
    draw(DRAW, "sceGxmDraw");
    draw(INSTANCED, "sceGxmDrawInstanced");
    draw(PRECOMPUTED, "sceGxmDrawPrecomputed");
    draw(DRAW, "sceGxmDraw after a precomputed one");
    sceGxmSetPrecomputedVertexState(render_context, NULL);
    sceGxmSetPrecomputedFragmentState(render_context, NULL);
    draw(DRAW, "sceGxmDraw with NULL");
    draw(PRECOMPUTED, "sceGxmDrawPrecomputed with NULL");
    end(scene);
}

int main(void) {
    set_up();
    static SceGxmPrecomputedVertexState second_column, third_column;
    static SceGxmPrecomputedFragmentState green_texture, blue_texture, blue_color;
    make_vertex_state(&second_column, 1);
    make_vertex_state(&third_column, 2);
    init_fragment_state(&green_texture, texture_program);
    check(sceGxmPrecomputedFragmentStateSetTexture(&green_texture, 0, &green));
    init_fragment_state(&blue_texture, texture_program);
    check(sceGxmPrecomputedFragmentStateSetAllTextures(&blue_texture, &blue));
    init_fragment_state(&blue_color, color_program);
    void *color = new_data(sceGxmProgramGetDefaultUniformBufferSize(clear_f_gxp));
    set_color(color, BLUE);
    sceGxmPrecomputedFragmentStateSetDefaultUniformBuffer(&blue_color, color);
    PRINT("make the states", draw_error);
    draw_error = 0;
    PRINT("the fragment state has its uniform buffer",
          sceGxmPrecomputedFragmentStateGetDefaultUniformBuffer(&blue_color) == color);

    draw_with_state(texture_program, &second_column, NULL, "vertex state");
    draw_with_state(texture_program, NULL, &green_texture, "texture in the state");
    draw_with_state(color_program, NULL, &blue_color, "color in the state");
    draw_with_state(texture_program, &second_column, &green_texture, "both states");

    begin(texture_program);
    set_context(texture_program);
    sceGxmSetPrecomputedVertexState(render_context, &second_column);
    sceGxmSetPrecomputedFragmentState(render_context, &green_texture);
    draw(DRAW, "first states");
    sceGxmSetPrecomputedVertexState(render_context, &third_column);
    sceGxmSetPrecomputedFragmentState(render_context, &blue_texture);
    draw(DRAW, "second states");
    sceGxmSetPrecomputedVertexState(render_context, &second_column);
    draw(DRAW, "first vertex state");
    sceGxmSetPrecomputedFragmentState(render_context, &green_texture);
    draw(DRAW, "first fragment state");
    end("states in turns");

    // The states are still set. The context has no uniform buffer in a new scene, and the states don't need one.
    begin(texture_program);
    draw(DRAW, "sceGxmDraw");
    draw(PRECOMPUTED, "sceGxmDrawPrecomputed");
    end("set in the scene before");

    // The GPU doesn't use the states between two scenes, so they can be changed
    sceGxmPrecomputedVertexStateSetDefaultUniformBuffer(&second_column, new_matrix(3));
    check(sceGxmPrecomputedFragmentStateSetTexture(&green_texture, 0, &blue));
    begin(texture_program);
    draw(DRAW, "sceGxmDraw");
    draw(PRECOMPUTED, "sceGxmDrawPrecomputed");
    end("changed after the scene before");

    sceGxmSetPrecomputedVertexState(render_context, NULL);
    sceGxmSetPrecomputedFragmentState(render_context, NULL);
    int error;
    SceGxmFragmentProgram *mask_program = render_mask_update_program(&error);
    PRINT("make a mask update program", error);
    if (mask_program != NULL) {
        SceGxmPrecomputedFragmentState state;
        PRINT("a state for a mask update program",
              sceGxmPrecomputedFragmentStateInit(&state, mask_program, new_data(4096)));
    }
    test_exit();
    return 0;
}
