// Checks what a precomputed draw uses: the vertex streams, indices, primitive type and instances of its object, and the
// programs, uniform buffers and textures of the context. The draws after it use the streams of the context again.
#include "vertex_cells.h"

#define U8 SCE_GXM_ATTRIBUTE_FORMAT_U8
#define INSTANCES 4

static SceGxmVertexProgram *program, *instanced;
static SceGxmFragmentProgram *add;

// Four vertices with the same color
static const void *new_colors(unsigned char red) {
    unsigned char(*colors)[4] = new_data(4 * 4);
    for (int i = 0; i < 4; i++) {
        const unsigned char color[4] = { red, 20, 30, 40 };
        sceClibMemcpy(colors[i], color, sizeof(color));
    }
    return colors;
}

static void init_draw(SceGxmPrecomputedDraw *draw, SceGxmVertexProgram *vertex, const void *corners,
                      const void *colors) {
    const void *const streams[2] = { corners, colors };
    check(sceGxmPrecomputedDrawInit(draw, vertex, new_data(sceGxmGetPrecomputedDrawSize(vertex))));
    check(sceGxmPrecomputedDrawSetAllVertexStreams(draw, streams));
}

// An object that fills a cell as a triangle strip
static void init_strip(SceGxmPrecomputedDraw *draw, int cell, unsigned char red) {
    init_draw(draw, program, cell_corners(cell), new_colors(red));
    sceGxmPrecomputedDrawSetParams(draw, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, strip_indices(),
                                   4);
}

// Moves the draws after it by cells to the right
static void move_right(int cells) {
    const float matrix[16] = {
        2.0f / SIZE, 0, 0, 0, 0, -2.0f / SIZE, 0, 0, 0, 0, 1, 0, 2.0f * CELL * cells / SIZE - 1, 1, 0, 1,
    };
    void *uniforms;
    const int reserved = sceGxmReserveVertexDefaultUniformBuffer(render_context, &uniforms);
    check(reserved);
    if (reserved == 0)
        check(sceGxmSetUniformDataF(uniforms, matrix_parameter, 0, 16, matrix));
}

int main(void) {
    set_up_cells();
    static const SceGxmBlendInfo blend = {
        .colorMask = SCE_GXM_COLOR_MASK_ALL,
        .colorFunc = SCE_GXM_BLEND_FUNC_ADD,
        .alphaFunc = SCE_GXM_BLEND_FUNC_ADD,
        .colorSrc = SCE_GXM_BLEND_FACTOR_ONE,
        .colorDst = SCE_GXM_BLEND_FACTOR_ONE,
        .alphaSrc = SCE_GXM_BLEND_FACTOR_ONE,
        .alphaDst = SCE_GXM_BLEND_FACTOR_ONE,
    };
    int error;
    add = render_value_program_output(&blend, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("make the program that adds", error);
    if (add == NULL)
        test_exit();
    program = make_color_program(U8, 4, 0, 4, SCE_GXM_INDEX_SOURCE_INDEX_16BIT);
    instanced = make_color_program(U8, 4, 0, 4, SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT);

    static SceGxmPrecomputedDraw strip, fan, words, instances, twice, added, streams, params;
    init_strip(&strip, 0, 1);
    init_strip(&twice, 6, 7);
    init_strip(&added, 8, 9);

    // The third and fourth corner in the order of a fan
    static const unsigned short fan_order[4] = { 0, 1, 3, 2 };
    unsigned short *fan_indices = new_data(sizeof(fan_order));
    sceClibMemcpy(fan_indices, fan_order, sizeof(fan_order));
    init_draw(&fan, program, cell_corners(3), new_colors(4));
    sceGxmPrecomputedDrawSetParams(&fan, SCE_GXM_PRIMITIVE_TRIANGLE_FAN, SCE_GXM_INDEX_FORMAT_U16, fan_indices, 4);

    static const unsigned int word_order[6] = { 0, 1, 2, 1, 2, 3 };
    unsigned int *word_indices = new_data(sizeof(word_order));
    sceClibMemcpy(word_indices, word_order, sizeof(word_order));
    init_draw(&words, program, cell_corners(4), new_colors(5));
    sceGxmPrecomputedDrawSetParams(&words, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U32, word_indices, 6);

    // Instance i has the color (1 << i, 1, i, 1), and the draws of all instances are added up
    unsigned char(*instance_colors)[4] = new_data(INSTANCES * 4);
    for (int i = 0; i < INSTANCES; i++) {
        const unsigned char color[4] = { 1 << i, 1, i, 1 };
        sceClibMemcpy(instance_colors[i], color, sizeof(color));
    }
    init_draw(&instances, instanced, cell_corners(5), instance_colors);
    sceGxmPrecomputedDrawSetParamsInstanced(&instances, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U32,
                                            word_indices, 6 * INSTANCES, 6);
    PRINT("make the draws", draw_error);
    draw_error = 0;

    begin_cells();
    set_programs(program, opaque);
    check(sceGxmSetVertexStream(render_context, 0, cell_corners(1)));
    check(sceGxmSetVertexStream(render_context, 1, new_colors(2)));
    check(sceGxmDrawPrecomputed(render_context, &strip));
    check(sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, strip_indices(), 4));
    check(sceGxmSetVertexStream(render_context, 0, cell_corners(2)));
    check(sceGxmDrawPrecomputed(render_context, &strip));
    check(sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, strip_indices(), 4));
    check(sceGxmDrawPrecomputed(render_context, &fan));
    check(sceGxmDrawPrecomputed(render_context, &words));
    check(sceGxmDrawPrecomputed(render_context, &twice));
    move_right(1);
    check(sceGxmDrawPrecomputed(render_context, &twice));
    set_programs(program, add);
    check(sceGxmDrawPrecomputed(render_context, &added));
    check(sceGxmDrawPrecomputed(render_context, &added));
    set_programs(instanced, add);
    check(sceGxmDrawPrecomputed(render_context, &instances));
    end_cells("one scene");
    print_cell(0, "precomputed draw");
    print_cell(1, "normal draw after it");
    print_cell(2, "normal draw after it with another stream 0");
    print_cell(3, "triangle fan");
    print_cell(4, "32 bit indices");
    print_cell(5, "4 instances");
    print_cell(6, "drawn twice");
    print_cell(7, "drawn twice with another matrix");
    print_cell(8, "added twice");

    // An object can be changed while the GPU doesn't use it
    init_strip(&streams, 0, 1);
    float(*corners)[3] = new_data(8 * CORNER_STRIDE);
    unsigned char(*colors)[4] = new_data(8 * 4);
    unsigned short *second_half = new_data(4 * sizeof(*second_half));
    for (int i = 0; i < 8; i++) {
        const unsigned char color[4] = { i / 4 + 1, 0, 0, 1 };
        cell_corner(i / 4 + 1, i % 4, corners[i]);
        sceClibMemcpy(colors[i], color, sizeof(color));
    }
    for (int i = 0; i < 4; i++)
        second_half[i] = 4 + i;
    init_draw(&params, program, corners, colors);
    sceGxmPrecomputedDrawSetParams(&params, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16,
                                   strip_indices(), 4);
    static const char *const scenes[2] = { "before the changes", "after the changes" };
    for (int i = 0; i < 2; i++) {
        if (i == 1) {
            check(sceGxmPrecomputedDrawSetVertexStream(&streams, 1, new_colors(100)));
            sceGxmPrecomputedDrawSetParams(&params, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16,
                                           second_half, 4);
        }
        begin_cells();
        set_programs(program, opaque);
        check(sceGxmDrawPrecomputed(render_context, &streams));
        check(sceGxmDrawPrecomputed(render_context, &params));
        end_cells(scenes[i]);
        print_cell(0, i == 0 ? "first colors" : "other colors");
        print_cell(1, i == 0 ? "first indices" : "other indices, first cell");
        print_cell(2, i == 0 ? "first indices, second cell" : "other indices");
    }
    test_exit();
    return 0;
}
