// Checks where a draw reads its vertices, with colors of 8 bit integers in all of them. Bytes that nothing has to read
// are 0x5A, so a wrong place shows as another color.
// - Colors in a stream of their own with offsets up to 65532, with strides that are not a multiple of 4, with strides
//   up to 2048, and with a stride of 0 at far offsets.
// - Positions and colors in one stream: in both orders, one array after the other, and packed into 15 bytes.
// - A position and a color that read the same bytes.
// - Streams 3 and 15 with nothing in the others.
// - Draws after each other that change only the stream, or that use streams with and without a stride in turns.
#include "vertex_cells.h"

#define F32 SCE_GXM_ATTRIBUTE_FORMAT_F32
#define U8 SCE_GXM_ATTRIBUTE_FORMAT_U8
#define INDEX SCE_GXM_INDEX_SOURCE_INDEX_16BIT

typedef struct color_place {
    unsigned short offset, stride;
} color_place;

#define PLACE_COUNT 20

static const color_place places[PLACE_COUNT] = {
    { 0, 4 },    { 2044, 4 }, { 2047, 4 }, { 2048, 4 },    { 2052, 8 },    { 4097, 8 },     { 65532, 16 },
    { 0, 5 },    { 0, 6 },    { 1, 7 },    { 3, 13 },      { 0, 512 },     { 508, 512 },    { 0, 2044 },
    { 0, 2048 }, { 0, 0 },    { 7, 0 },    { 2044, 0 },    { 2048, 0 },    { 65532, 0 },
};

// A color with other parts for each cell
static unsigned int cell_number_color(int cell) {
    return 0xFF000000u | (unsigned int)(255 - cell) << 16 | 0x3300u | (unsigned int)cell;
}

static void put(unsigned char *place, unsigned int color) {
    sceClibMemcpy(place, &color, sizeof(color));
}

// Four colors, stride bytes apart from offset on
static const void *new_colors(unsigned int offset, unsigned int stride, unsigned int color) {
    unsigned char *colors = new_data(offset + 3 * stride + 8);
    for (int i = 0; i < 4; i++)
        put(colors + offset + i * stride, color);
    return colors;
}

// Fills a cell with positions and colors in one stream
static void draw_shared(int cell, unsigned short position_offset, unsigned short color_offset, unsigned char components,
                        unsigned short stride) {
    const SceGxmVertexAttribute position = { 0, position_offset, F32, 3, 0 };
    const SceGxmVertexAttribute color = { 0, color_offset, U8, components, 0 };
    const SceGxmVertexStream stream = { stride, INDEX };
    const unsigned int last = position_offset > color_offset ? position_offset : color_offset;
    unsigned char *vertices = new_data(last + 3 * stride + CORNER_STRIDE + 4);
    const unsigned int value = cell_number_color(cell);
    for (int i = 0; i < 4; i++) {
        float corner[3];
        cell_corner(cell, i, corner);
        sceClibMemcpy(vertices + position_offset + i * stride, corner, sizeof(corner));
        sceClibMemcpy(vertices + color_offset + i * stride, &value, components);
    }
    set_programs(make_program(position, color, &stream, 1), opaque);
    check(sceGxmSetVertexStream(render_context, 0, vertices));
    check(sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, strip_indices(), 4));
}

// Fills a cell whose color is the depth of its position, 0.5
static void draw_same_bytes(int cell) {
    const SceGxmVertexAttribute position = { 0, 0, F32, 3, 0 };
    const SceGxmVertexAttribute color = { 0, 8, F32, 1, 0 };
    const SceGxmVertexStream stream = { CORNER_STRIDE, INDEX };
    set_programs(make_program(position, color, &stream, 1), opaque);
    check(sceGxmSetVertexStream(render_context, 0, cell_corners(cell)));
    check(sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, strip_indices(), 4));
}

// Fills a cell with positions in stream 15 and colors in stream 3
static void draw_far_streams(int cell) {
    const SceGxmVertexAttribute position = { 15, 0, F32, 3, 0 };
    const SceGxmVertexAttribute color = { 3, 0, U8, 4, 0 };
    SceGxmVertexStream streams[16];
    for (int i = 0; i < 16; i++)
        streams[i] = (SceGxmVertexStream){ 0, INDEX };
    streams[15].stride = CORNER_STRIDE;
    streams[3].stride = 4;
    set_programs(make_program(position, color, streams, 16), opaque);
    check(sceGxmSetVertexStream(render_context, 15, cell_corners(cell)));
    check(sceGxmSetVertexStream(render_context, 3, new_colors(0, 4, cell_number_color(cell))));
    check(sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, strip_indices(), 4));
}

static int wrong_cells(int first, int count, const unsigned int expected[2]) {
    int wrong = 0;
    for (int cell = first; cell < first + count; cell++)
        wrong += cell_color(cell, 0) != expected[0] || cell_color(cell, 1) != expected[1];
    return wrong;
}

int main(void) {
    set_up_cells();

    begin_cells();
    for (int i = 0; i < PLACE_COUNT; i++)
        draw_cell(i, make_color_program(U8, 4, places[i].offset, places[i].stride, INDEX),
                  new_colors(places[i].offset, places[i].stride, cell_number_color(i)));
    end_cells("colors in their own stream");
    for (int i = 0; i < PLACE_COUNT; i++) {
        char name[48];
        sceClibSnprintf(name, sizeof(name), "offset %d, stride %d", places[i].offset, places[i].stride);
        print_cell(i, name);
    }

    begin_cells();
    draw_shared(0, 0, 12, 4, 16);
    draw_shared(1, 4, 0, 4, 16);
    draw_shared(2, 0, 3000, 4, 16);
    draw_shared(3, 3000, 0, 4, 16);
    draw_shared(4, 0, 12, 3, 15);
    draw_same_bytes(5);
    draw_far_streams(6);
    end_cells("shared streams");
    static const char *const names[7] = {
        "position, then color",  "color, then position",    "all positions, then all colors",
        "all colors, then all positions", "packed into 15 bytes", "color from the depth", "streams 15 and 3",
    };
    for (int i = 0; i < 7; i++)
        print_cell(i, names[i]);

    // Three programs in turns: one color for all vertices, one for each vertex, and one for each vertex further apart
    SceGxmVertexProgram *const programs[3] = {
        make_color_program(U8, 4, 0, 0, INDEX),
        make_color_program(U8, 4, 0, 4, INDEX),
        make_color_program(U8, 4, 2100, 12, INDEX),
    };
    static const color_place program_places[3] = { { 0, 0 }, { 0, 4 }, { 2100, 12 } };
    static const unsigned int colors[2] = { 0xFF0000FFu, 0x00FFFF00u };
    // 255 as a half float is 0x5BF8
    static const unsigned int halves[2][2] = { { 0x00005BF8u, 0x5BF80000u }, { 0x5BF80000u, 0x00005BF8u } };
    begin_cells();
    // Row 0 and 1: the programs in turns. Row 2: twice the same program after each other, only the stream changes.
    for (int cell = 0; cell < 3 * CELLS_IN_ROW; cell++) {
        const int p = cell < 2 * CELLS_IN_ROW ? cell % 3 : cell / 2 % 3;
        const color_place *place = &program_places[p];
        draw_cell(cell, programs[p],
                  new_colors(place->offset, place->stride, colors[cell < 2 * CELLS_IN_ROW ? cell / 3 % 2 : cell % 2]));
    }
    end_cells("programs in turns");
    int wrong = 0;
    for (int cell = 0; cell < 2 * CELLS_IN_ROW; cell++)
        wrong += wrong_cells(cell, 1, halves[cell / 3 % 2]);
    PRINT("wrong cells with another program for each draw", wrong);
    wrong = 0;
    for (int cell = 2 * CELLS_IN_ROW; cell < 3 * CELLS_IN_ROW; cell++)
        wrong += wrong_cells(cell, 1, halves[cell % 2]);
    PRINT("wrong cells with another stream for each draw", wrong);
    test_exit();
    return 0;
}
