// What a scene stores for colors below 0 and above 1 in the signed, unsigned and float color formats, and what
// textures of the surface have. render_store_encodings has the colors from 0 to 1, and render_store_out_of_range the
// ones that signed formats can't hold.
// The first scene draws 8 cells of 4x4 pixels to a surface of the format. Cell i has values[i] in red, and the second,
// fourth and sixth value after it in green, blue and alpha. The test prints the first pixel of each cell in memory.
// Then two scenes draw the surface to a F16F16F16F16 one: as a texture with the same pixels, and as one that is twice
// as wide, with half of the components in each texel. The test prints how many texels are not what memory has.
// The shader reads components of 8 bits and half floats as half floats, and larger ones as 32 bit floats, which is what
// each kind needs.
#include "shader_code.h"
#include "vertex_cells.h"

#define CELLS 8

enum kind { U8N, S8N, U16N, S16N, F16, F32, PACKED };

typedef struct format_case {
    const char *name;
    SceGxmColorFormat color;
    SceGxmOutputRegisterFormat output;
    // In a pixel
    unsigned int bytes;
    enum kind kind;
    int components;
    // How many textures the test draws: one with the same pixels, and one with half of the components
    int textures;
    SceGxmTextureFormat same, half;
} format_case;

#define FORMAT(f, output, bytes) #f, SCE_GXM_COLOR_FORMAT_##f, SCE_GXM_OUTPUT_REGISTER_FORMAT_##output, bytes
#define TEXTURE(f) SCE_GXM_TEXTURE_FORMAT_##f

static const format_case formats[] = {
    { FORMAT(U8U8U8U8_ABGR, UCHAR4, 4), U8N, 4, 2, TEXTURE(U8U8U8U8_ABGR), TEXTURE(U8U8_GR) },
    { FORMAT(S8_R, CHAR4, 1), S8N, 1, 1, TEXTURE(S8_R), 0 },
    { FORMAT(S8S8_GR, CHAR4, 2), S8N, 2, 2, TEXTURE(S8S8_GR), TEXTURE(S8_R) },
    { FORMAT(S8S8S8S8_ABGR, CHAR4, 4), S8N, 4, 2, TEXTURE(S8S8S8S8_ABGR), TEXTURE(S8S8_GR) },
    { FORMAT(U16_R, USHORT2, 2), U16N, 1, 1, TEXTURE(U16_R), 0 },
    { FORMAT(U16U16_GR, USHORT2, 4), U16N, 2, 2, TEXTURE(U16U16_GR), TEXTURE(U16_R) },
    { FORMAT(S16_R, SHORT2, 2), S16N, 1, 1, TEXTURE(S16_R), 0 },
    { FORMAT(S16S16_GR, SHORT2, 4), S16N, 2, 2, TEXTURE(S16S16_GR), TEXTURE(S16_R) },
    { FORMAT(F16_R, HALF2, 2), F16, 1, 1, TEXTURE(F16_R), 0 },
    { FORMAT(F16F16_GR, HALF2, 4), F16, 2, 2, TEXTURE(F16F16_GR), TEXTURE(F16_R) },
    { FORMAT(F16F16F16F16_ABGR, HALF4, 8), F16, 4, 2, TEXTURE(F16F16F16F16_ABGR), TEXTURE(F16F16_GR) },
    { FORMAT(F32_R, FLOAT, 4), F32, 1, 1, TEXTURE(F32_R), 0 },
    { FORMAT(F32F32_GR, FLOAT2, 8), F32, 2, 2, TEXTURE(F32F32_GR), TEXTURE(F32_R) },
    { FORMAT(SE5M9M9M9_BGR, HALF4, 4), PACKED, 0, 0, 0, 0 },
    { FORMAT(F11F11F10_RGB, HALF4, 4), PACKED, 0, 0, 0, 0 },
    { FORMAT(U2F10F10F10_ABGR, HALF4, 4), PACKED, 0, 0, 0, 0 },
};

#define FORMAT_COUNT (int)(sizeof(formats) / sizeof(formats[0]))

static const float values[CELLS] = { -0.375f, -1, -0.75f, -0.25f, -0.00390625f, 0.25f, 1, 1.5f };

static volatile unsigned char *memory;
// These read half floats and 32 bit floats
static SceGxmFragmentProgram *half_program, *float_program;

static float half_value(unsigned int half) {
    const unsigned int exponent = half >> 10 & 31;
    const float fraction = (half & 0x3FF) / 1024.0f;
    const float value = exponent == 0 ? fraction * 0x1p-14f : (1 + fraction) * (1u << exponent) * 0x1p-15f;
    return half & 0x8000 ? -value : value;
}

// Component i of the pixels or texels at data
static float component(enum kind kind, const volatile void *data, int i) {
    switch (kind) {
    case U8N:
        return ((const volatile unsigned char *)data)[i] / 255.0f;
    case S8N: {
        const int value = ((const volatile signed char *)data)[i];
        return value < -127 ? -1 : value / 127.0f;
    }
    case U16N:
        return ((const volatile unsigned short *)data)[i] / 65535.0f;
    case S16N: {
        const int value = ((const volatile short *)data)[i];
        return value < -32767 ? -1 : value / 32767.0f;
    }
    case F16:
        return half_value(((const volatile unsigned short *)data)[i]);
    default:
        return ((const volatile float *)data)[i];
    }
}

static void draw_cells(const format_case *format, const float (*colors)[4]) {
    SceGxmColorSurface tested;
    const int wide = format->bytes == 8 || format->output == SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4;
    int error = sceGxmColorSurfaceInit(&tested, format->color, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                       wide ? SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT : SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                       SIZE, SIZE, SIZE, (void *)memory);
    PRINTF(error, "%s: make the surface", format->name);
    opaque = render_value_program_output(NULL, format->output, &error);
    PRINTF(error, "%s: make the fragment program", format->name);
    if (opaque == NULL)
        test_exit();
    SceGxmVertexProgram *vertex_program =
        make_color_program(SCE_GXM_ATTRIBUTE_FORMAT_F32, 4, 0, 0, SCE_GXM_INDEX_SOURCE_INDEX_16BIT);
    check(render_begin_surface(target, NULL, &tested, NULL, SIZE, SIZE));
    for (int cell = 0; cell < CELLS; cell++)
        draw_cell(cell, vertex_program, colors[cell]);
    end_cells(format->name);
}

static void print_memory(const format_case *format) {
    int different = 0;
    for (int cell = 0; cell < CELLS; cell++) {
        const volatile unsigned char *first = memory + cell * CELL * format->bytes;
        unsigned int words[2] = { 0 };
        for (unsigned int i = 0; i < format->bytes; i++)
            words[i / 4] |= (unsigned int)first[i] << i % 4 * 8;
        PRINTF(words[0], "%s: cell %d", format->name, cell);
        if (format->bytes > 4)
            PRINTF(words[1], "%s: cell %d, second word", format->name, cell);
        for (int y = 0; y < CELL; y++)
            for (unsigned int i = 0; i < CELL * format->bytes; i++)
                different += first[y * SIZE * format->bytes + i] != first[i % format->bytes];
    }
    PRINTF(different, "%s: bytes that are not like in the first pixel of their cell", format->name);
}

// Draws the cells as a texture with this many components in a texel
static void check_texture(const format_case *format, const char *name, SceGxmTextureFormat texture_format,
                          int components) {
    const int texels_in_pixel = format->components / components;
    const int texture_width = SIZE * texels_in_pixel;
    const int width = CELLS * CELL * texels_in_pixel;
    SceGxmTexture texture;
    check(sceGxmTextureInitLinear(&texture, (const void *)memory, texture_format, texture_width, SIZE, 1));
    check(sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT));
    check(sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT));
    const int reads_floats = format->kind == U16N || format->kind == S16N || format->kind == F32;
    begin_cells();
    render_textured_rect(reads_floats ? float_program : half_program, &texture, 0, 0, width, CELL, 0, 0,
                         (float)width / texture_width, (float)CELL / SIZE);
    end_cells(name);
    const unsigned int texel_bytes = format->bytes / texels_in_pixel;
    int wrong = 0;
    for (int y = 0; y < CELL; y++)
        for (int x = 0; x < width; x++)
            for (int i = 0; i < components; i++) {
                const volatile unsigned int *pixel = pixels[y * SIZE + x];
                // A pixel has four half floats, or the first two 32 bit floats as they are
                const float read = component(reads_floats ? F32 : F16, pixel, i);
                const volatile unsigned char *texel = memory + (y * texture_width + x) * texel_bytes;
                const float difference = read - component(format->kind, texel, i);
                // A NaN is wrong too
                wrong += !(difference >= -0.001f && difference <= 0.001f);
            }
    PRINTF(wrong, "%s: wrong components", name);
}

int main(void) {
    set_up_cells();
    int error;
    memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SIZE * SIZE * 8, &error);
    PRINT("make the memory of the tested surfaces", error);
    half_program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("make the fragment program that reads half floats", error);
    static shader_code float_code;
    float_program = shader_texture(&float_code, SHADER_READ_FLOAT, &error);
    PRINT("make the fragment program that reads 32 bit floats", error);
    if (memory == NULL || half_program == NULL || float_program == NULL)
        test_exit();
    float(*colors)[4] = new_data(CELLS * sizeof(*colors));
    for (int cell = 0; cell < CELLS; cell++)
        for (int i = 0; i < 4; i++)
            colors[cell][i] = values[(cell + 2 * i) % CELLS];
    for (int f = 0; f < FORMAT_COUNT; f++) {
        const format_case *format = &formats[f];
        sceClibMemset((void *)memory, 0x5A, SIZE * SIZE * 8);
        draw_cells(format, colors);
        print_memory(format);
        char name[48];
        if (format->textures > 0) {
            sceClibSnprintf(name, sizeof(name), "%s as a texture", format->name);
            check_texture(format, name, format->same, format->components);
        }
        if (format->textures > 1) {
            sceClibSnprintf(name, sizeof(name), "%s as a texture with half pixels", format->name);
            check_texture(format, name, format->half, format->components / 2);
        }
    }
    test_exit();
    return 0;
}
