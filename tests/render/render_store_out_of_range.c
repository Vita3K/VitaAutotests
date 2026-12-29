// What a scene stores for colors that are far outside of the range of a format. They become the largest value, or the
// smallest one, which is -127 and not -128 in signed formats of 8 bits, and -32767 in those of 16 bits.
// render_store_signed_values has the colors from -1 to 1.5.
//
// The scene draws 8 cells of 4x4 pixels to a surface of the format, with one value for all components of a cell. A line
// has the value and the first pixel of the cell.
#include "vertex_cells.h"

#define CELLS 8

typedef struct format_case {
    const char *name;
    SceGxmColorFormat color;
    SceGxmOutputRegisterFormat output;
    // In a pixel
    int bytes;
} format_case;

#define FORMAT(f, output, bytes) { #f, SCE_GXM_COLOR_FORMAT_##f, SCE_GXM_OUTPUT_REGISTER_FORMAT_##output, bytes }

static const format_case formats[] = {
    FORMAT(U8U8U8U8_ABGR, UCHAR4, 4), FORMAT(S8_R, CHAR4, 1),           FORMAT(S8S8_GR, CHAR4, 2),
    FORMAT(S8S8S8S8_ABGR, CHAR4, 4),  FORMAT(U16_R, USHORT2, 2),        FORMAT(S16_R, SHORT2, 2),
    FORMAT(U16U16_GR, USHORT2, 4),    FORMAT(S16S16_GR, SHORT2, 4),
};

static const float values[CELLS] = { -100, -2, -1.5f, -1.25f, 1.25f, 1.5f, 2, 100 };

static void draw_cells(const format_case *format, volatile unsigned char *memory) {
    SceGxmColorSurface tested;
    check(sceGxmColorSurfaceInit(&tested, format->color, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                 SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE, (void *)memory));
    int error;
    opaque = render_value_program_output(NULL, format->output, &error);
    PRINTF(error, "%s: make the fragment program", format->name);
    if (opaque == NULL)
        test_exit();
    SceGxmVertexProgram *vertex_program =
        make_color_program(SCE_GXM_ATTRIBUTE_FORMAT_F32, 4, 0, 0, SCE_GXM_INDEX_SOURCE_INDEX_16BIT);
    check(render_begin_surface(target, NULL, &tested, NULL, SIZE, SIZE));
    for (int cell = 0; cell < CELLS; cell++) {
        float *const color = new_data(4 * sizeof(float));
        for (int i = 0; i < 4; i++)
            color[i] = values[cell];
        draw_cell(cell, vertex_program, color);
    }
    end_cells(format->name);
}

int main(void) {
    set_up_cells();
    int error;
    volatile unsigned char *const memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SIZE * SIZE * 4, &error);
    PRINT("make the memory of the tested surfaces", error);
    if (memory == NULL)
        test_exit();
    for (unsigned int f = 0; f < sizeof(formats) / sizeof(formats[0]); f++) {
        const format_case *const format = &formats[f];
        sceClibMemset((void *)memory, 0x5A, SIZE * SIZE * 4);
        draw_cells(format, memory);
        for (int cell = 0; cell < CELLS; cell++) {
            const volatile unsigned char *const first = memory + cell * CELL * format->bytes;
            unsigned int pixel = 0;
            for (int i = 0; i < format->bytes; i++)
                pixel |= (unsigned int)first[i] << i * 8;
            int different = 0;
            for (int y = 0; y < CELL; y++)
                for (int i = 0; i < CELL * format->bytes; i++)
                    different += first[y * SIZE * format->bytes + i] != first[i % format->bytes];
            PRINTF(pixel, "%s, %d hundredths", format->name, (int)(values[cell] * 100));
            if (different != 0)
                PRINTF(different, "%s, bytes that are not like in the first pixel", format->name);
        }
    }
    test_exit();
    return 0;
}
