// Checks which element of a stream each vertex gets, with streams indexed by the index or by the instance, for both
// sizes of the indices and of what they are multiplied with.
// Instances: a cell is drawn 4 times as two triangles, and the colors of the draws are added up. Instance i has the
// color (1 << i, 1, i, 1), so red shows which elements were read and green how many draws there were.
// Indices: the colors of a cell start at element 5, and all other elements have a wrong color.
#include "vertex_cells.h"

#define U8 SCE_GXM_ATTRIBUTE_FORMAT_U8
// The most instances a case draws
#define INSTANCES 4

static SceGxmFragmentProgram *add;

// The indices of a cell as two triangles, from first on
static const void *new_indices(SceGxmIndexFormat format, unsigned int first) {
    static const unsigned char corners[6] = { 0, 1, 2, 1, 2, 3 };
    unsigned short *halves = new_data(6 * 4);
    unsigned int *words = (unsigned int *)halves;
    for (int i = 0; i < 6; i++) {
        if (format == SCE_GXM_INDEX_FORMAT_U16)
            halves[i] = first + corners[i];
        else
            words[i] = first + corners[i];
    }
    return halves;
}

// The colors of the instances, stride bytes apart from offset on
static const void *new_instance_colors(unsigned int offset, unsigned int stride) {
    unsigned char *colors = new_data(offset + INSTANCES * stride + 8);
    for (int i = INSTANCES - 1; i >= 0; i--) {
        const unsigned char color[4] = { 1 << i, 1, i, 1 };
        sceClibMemcpy(colors + offset + i * stride, color, sizeof(color));
    }
    return colors;
}

typedef struct instance_case {
    const char *name;
    unsigned short offset, stride;
    SceGxmIndexSource source;
    SceGxmIndexFormat format;
    // 0 for sceGxmDraw()
    int instances;
} instance_case;

#define CASE_COUNT 9

static const instance_case cases[CASE_COUNT] = {
    { "16 bit instance, 16 bit indices", 0, 4, SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT, SCE_GXM_INDEX_FORMAT_U16, 4 },
    { "32 bit instance, 16 bit indices", 0, 4, SCE_GXM_INDEX_SOURCE_INSTANCE_32BIT, SCE_GXM_INDEX_FORMAT_U16, 4 },
    { "16 bit instance, 32 bit indices", 0, 4, SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT, SCE_GXM_INDEX_FORMAT_U32, 4 },
    { "32 bit instance, 32 bit indices", 0, 4, SCE_GXM_INDEX_SOURCE_INSTANCE_32BIT, SCE_GXM_INDEX_FORMAT_U32, 4 },
    { "offset 2100, stride 7", 2100, 7, SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT, SCE_GXM_INDEX_FORMAT_U16, 4 },
    { "instance with a stride of 0", 0, 0, SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT, SCE_GXM_INDEX_FORMAT_U16, 4 },
    { "index with a stride of 0", 0, 0, SCE_GXM_INDEX_SOURCE_INDEX_16BIT, SCE_GXM_INDEX_FORMAT_U16, 4 },
    { "3 instances", 0, 4, SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT, SCE_GXM_INDEX_FORMAT_U16, 3 },
    { "not instanced", 0, 4, SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT, SCE_GXM_INDEX_FORMAT_U16, 0 },
};

static void draw_instances(int cell, const instance_case *c) {
    set_programs(make_color_program(U8, 4, c->offset, c->stride, c->source), add);
    check(sceGxmSetVertexStream(render_context, 0, cell_corners(cell)));
    check(sceGxmSetVertexStream(render_context, 1, new_instance_colors(c->offset, c->stride)));
    const void *indices = new_indices(c->format, 0);
    if (c->instances == 0)
        check(sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLES, c->format, indices, 6));
    else
        check(sceGxmDrawInstanced(render_context, SCE_GXM_PRIMITIVE_TRIANGLES, c->format, indices, 6 * c->instances,
                                  6));
}

// Fills a cell with elements 5 to 8 of both streams
static void draw_later_elements(int cell, SceGxmIndexSource source, SceGxmIndexFormat format) {
    const SceGxmVertexAttribute position = { 0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3, 0 };
    const SceGxmVertexAttribute color = { 1, 0, U8, 4, 0 };
    const SceGxmVertexStream streams[2] = { { CORNER_STRIDE, source }, { 4, source } };
    float(*corners)[3] = new_data(10 * CORNER_STRIDE);
    unsigned char(*colors)[4] = new_data(10 * 4);
    for (int i = 0; i < 4; i++) {
        const unsigned char right[4] = { 10, 20, 30, 40 };
        cell_corner(cell, i, corners[5 + i]);
        sceClibMemcpy(colors[5 + i], right, sizeof(right));
    }
    set_programs(make_program(position, color, streams, 2), opaque);
    check(sceGxmSetVertexStream(render_context, 0, corners));
    check(sceGxmSetVertexStream(render_context, 1, colors));
    check(sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLES, format, new_indices(format, 5), 6));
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

    begin_cells();
    for (int i = 0; i < CASE_COUNT; i++)
        draw_instances(i, &cases[i]);
    end_cells("instances");
    for (int i = 0; i < CASE_COUNT; i++)
        print_cell(i, cases[i].name);

    begin_cells();
    draw_later_elements(0, SCE_GXM_INDEX_SOURCE_INDEX_16BIT, SCE_GXM_INDEX_FORMAT_U16);
    draw_later_elements(1, SCE_GXM_INDEX_SOURCE_INDEX_32BIT, SCE_GXM_INDEX_FORMAT_U16);
    draw_later_elements(2, SCE_GXM_INDEX_SOURCE_INDEX_16BIT, SCE_GXM_INDEX_FORMAT_U32);
    draw_later_elements(3, SCE_GXM_INDEX_SOURCE_INDEX_32BIT, SCE_GXM_INDEX_FORMAT_U32);
    end_cells("indices from 5 on");
    static const char *const names[4] = {
        "16 bit index, 16 bit indices",
        "32 bit index, 16 bit indices",
        "16 bit index, 32 bit indices",
        "32 bit index, 32 bit indices",
    };
    for (int i = 0; i < 4; i++)
        print_cell(i, names[i]);
    test_exit();
    return 0;
}
