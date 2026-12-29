// Checks what a vertex program gets from an attribute of each format, with 1 to 4 components. The attribute is the
// color of value_v, which takes four, so the parts that are not in memory show too.
// A color comes from a stream with a stride of 0, where all vertices read the same element, and once more from a
// stream with one element for each vertex, all with the same values. The test prints the color for the first way, and
// for the second one how many of the halves of these colors are not the same.
// The values of an element that the attribute has no component for are in memory after it, so a component too many
// shows them. The values are ones where rounding to a half float can't end up at two results.
#include "vertex_cells.h"

typedef struct vertex_format {
    const char *name;
    unsigned char format;
    unsigned char bytes;
    unsigned int values[4];
} vertex_format;

#define FORMAT_COUNT 10

static const vertex_format formats[FORMAT_COUNT] = {
    { "U8", SCE_GXM_ATTRIBUTE_FORMAT_U8, 1, { 1, 100, 200, 255 } },
    { "S8", SCE_GXM_ATTRIBUTE_FORMAT_S8, 1, { -1, 100, -128, 127 } },
    { "U16", SCE_GXM_ATTRIBUTE_FORMAT_U16, 2, { 1, 1000, 40000, 65504 } },
    { "S16", SCE_GXM_ATTRIBUTE_FORMAT_S16, 2, { -1, 1000, -32768, 30000 } },
    { "U8N", SCE_GXM_ATTRIBUTE_FORMAT_U8N, 1, { 51, 102, 204, 255 } },
    { "S8N", SCE_GXM_ATTRIBUTE_FORMAT_S8N, 1, { 64, -127, -128, 127 } },
    { "U16N", SCE_GXM_ATTRIBUTE_FORMAT_U16N, 2, { 13107, 26214, 52428, 65535 } },
    { "S16N", SCE_GXM_ATTRIBUTE_FORMAT_S16N, 2, { 6553, -32767, -32768, 32767 } },
    { "F16", SCE_GXM_ATTRIBUTE_FORMAT_F16, 2, { 0x3E00, 0xC000, 0x7BFF, 0x0400 } },
    { "F32", SCE_GXM_ATTRIBUTE_FORMAT_F32, 4, { 0x3FC00000, 0xC0000000, 0x477FE000, 0x38800000 } },
};

// Four elements with the values of a format, stride bytes apart
static const void *new_elements(const vertex_format *format, unsigned int stride) {
    unsigned char *elements = new_data(4 * stride + 16);
    for (int i = 0; i < 4; i++)
        for (int c = 0; c < 4; c++)
            sceClibMemcpy(elements + i * stride + c * format->bytes, &format->values[c], format->bytes);
    return elements;
}

int main(void) {
    set_up_cells();
    begin_cells();
    for (int f = 0; f < FORMAT_COUNT; f++) {
        const vertex_format *format = &formats[f];
        const unsigned int stride = 4 * format->bytes + 4;
        for (int components = 1; components <= 4; components++) {
            const int cell = f * CELLS_IN_ROW + 2 * (components - 1);
            draw_cell(cell, make_color_program(format->format, components, 0, 0, SCE_GXM_INDEX_SOURCE_INDEX_16BIT),
                      new_elements(format, 0));
            draw_cell(cell + 1,
                      make_color_program(format->format, components, 0, stride, SCE_GXM_INDEX_SOURCE_INDEX_16BIT),
                      new_elements(format, stride));
        }
    }
    end_cells("formats");
    for (int f = 0; f < FORMAT_COUNT; f++) {
        int different = 0;
        for (int components = 1; components <= 4; components++) {
            const int cell = f * CELLS_IN_ROW + 2 * (components - 1);
            char name[32];
            sceClibSnprintf(name, sizeof(name), "%s x%d", formats[f].name, components);
            print_cell(cell, name);
            for (int part = 0; part < 2; part++)
                different += cell_color(cell, part) != cell_color(cell + 1, part);
        }
        PRINTF(different, "%s: other colors with one element for each vertex", formats[f].name);
    }
    test_exit();
    return 0;
}
