// Checks which component a texture gives to the shader as red, green, blue and alpha, for each component order of a
// surface and each one of a texture with the same base format.
// Every surface is linear, 32 by 32 pixels, in USER_RW_UNCACHE memory. A scene draws four columns of 8 pixels on it:
// one with only red at 1 and the other components at 0, then one with only green, only blue and only alpha. A second
// scene draws a texture for each order over an A8B8G8R8 output, 1:1 with point filtering in a row of 4 pixels. Then the
// CPU copies the surface to other memory, and a third scene does the same with the copy, which no scene drew to.
// The test prints four letters for each texture, for the red, green, blue and alpha the shader got: the component of
// the surface it is, or 0 or 1 if it is the same in every column. It is ? for anything else, like a texture component
// with bits of two surface components, and ! if the pixels of a column differ, which never happens. Then it prints the
// first pixel of each column of the surface in memory.
// A texture without an alpha of its own gives 1, so the U5U6U5, U8U8U8, F11F11F10 and SE5M9M9M9 textures end in 1.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 32
#define PIXELS (SIZE * SIZE)
#define COMPONENTS 4
#define COLUMN (SIZE / COMPONENTS)
#define MAX_ORDERS 8
#define ROW (SIZE / MAX_ORDERS)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

typedef struct format_case {
    const char *name;
    SceGxmColorBaseFormat color;
    SceGxmTextureBaseFormat texture;
    int bytes;
    // Whether the surface needs output registers of 64 bits
    int wide;
    int color_orders, texture_orders;
} format_case;

static const format_case formats[] = {
    { "U8U8U8U8", SCE_GXM_COLOR_BASE_FORMAT_U8U8U8U8, SCE_GXM_TEXTURE_BASE_FORMAT_U8U8U8U8, 4, 0, 4, 8 },
    { "U4U4U4U4", SCE_GXM_COLOR_BASE_FORMAT_U4U4U4U4, SCE_GXM_TEXTURE_BASE_FORMAT_U4U4U4U4, 2, 0, 4, 8 },
    { "U1U5U5U5", SCE_GXM_COLOR_BASE_FORMAT_U1U5U5U5, SCE_GXM_TEXTURE_BASE_FORMAT_U1U5U5U5, 2, 0, 4, 8 },
    { "U2U10U10U10", SCE_GXM_COLOR_BASE_FORMAT_U2U10U10U10, SCE_GXM_TEXTURE_BASE_FORMAT_U2U10U10U10, 4, 1, 4, 8 },
    { "U2F10F10F10", SCE_GXM_COLOR_BASE_FORMAT_U2F10F10F10, SCE_GXM_TEXTURE_BASE_FORMAT_U2F10F10F10, 4, 1, 4, 8 },
    { "F11F11F10", SCE_GXM_COLOR_BASE_FORMAT_F11F11F10, SCE_GXM_TEXTURE_BASE_FORMAT_F11F11F10, 4, 1, 2, 2 },
    { "U5U6U5", SCE_GXM_COLOR_BASE_FORMAT_U5U6U5, SCE_GXM_TEXTURE_BASE_FORMAT_U5U6U5, 2, 0, 2, 2 },
    { "U8U8U8", SCE_GXM_COLOR_BASE_FORMAT_U8U8U8, SCE_GXM_TEXTURE_BASE_FORMAT_U8U8U8, 3, 0, 2, 2 },
    { "SE5M9M9M9", SCE_GXM_COLOR_BASE_FORMAT_SE5M9M9M9, SCE_GXM_TEXTURE_BASE_FORMAT_SE5M9M9M9, 4, 1, 2, 2 },
};

static const char *const four_names[MAX_ORDERS] = { "ABGR", "ARGB", "RGBA", "BGRA", "1BGR", "1RGB", "RGB1", "BGR1" };
static const char *const three_names[2] = { "BGR", "RGB" };
static const unsigned int four_colors[4] = { SCE_GXM_COLOR_SWIZZLE4_ABGR, SCE_GXM_COLOR_SWIZZLE4_ARGB,
                                             SCE_GXM_COLOR_SWIZZLE4_RGBA, SCE_GXM_COLOR_SWIZZLE4_BGRA };
static const unsigned int three_colors[2] = { SCE_GXM_COLOR_SWIZZLE3_BGR, SCE_GXM_COLOR_SWIZZLE3_RGB };
static const unsigned int four_textures[MAX_ORDERS] = {
    SCE_GXM_TEXTURE_SWIZZLE4_ABGR, SCE_GXM_TEXTURE_SWIZZLE4_ARGB, SCE_GXM_TEXTURE_SWIZZLE4_RGBA,
    SCE_GXM_TEXTURE_SWIZZLE4_BGRA, SCE_GXM_TEXTURE_SWIZZLE4_1BGR, SCE_GXM_TEXTURE_SWIZZLE4_1RGB,
    SCE_GXM_TEXTURE_SWIZZLE4_RGB1, SCE_GXM_TEXTURE_SWIZZLE4_BGR1,
};
static const unsigned int three_textures[2] = { SCE_GXM_TEXTURE_SWIZZLE3_BGR, SCE_GXM_TEXTURE_SWIZZLE3_RGB };

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_program, *wide_color_program, *texture_program;

static int begin_scene(volatile void *memory, SceGxmColorFormat format, int wide) {
    SceGxmColorSurface surface;
    const SceGxmOutputRegisterSize size
        = wide ? SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT : SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT;
    const int error = sceGxmColorSurfaceInit(&surface, format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                             SCE_GXM_COLOR_SURFACE_SCALE_NONE, size, SIZE, SIZE, SIZE, (void *)memory);
    return error < 0 ? error : render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
}

// Draws a texture of memory for each order of the format over output, each in its own row
static int sample_orders(const format_case *format, const volatile void *memory, volatile unsigned int *output) {
    int error = begin_scene(output, SCE_GXM_COLOR_FORMAT_A8B8G8R8, 0);
    if (error < 0)
        return error;
    const unsigned int *orders = format->texture_orders == MAX_ORDERS ? four_textures : three_textures;
    for (int i = 0; i < format->texture_orders && error == 0; i++) {
        SceGxmTexture texture;
        error = sceGxmTextureInitLinear(&texture, (const void *)memory,
                                        (SceGxmTextureFormat)(format->texture | orders[i]), SIZE, SIZE, 0);
        if (error < 0)
            break;
        sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
        sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
        render_textured_rect(texture_program, &texture, 0, i * ROW, SIZE, (i + 1) * ROW, 0, 0, 1,
                             (float)ROW / SIZE);
    }
    const int ended = render_end_surface();
    return error < 0 ? error : ended;
}

// The letter for the component of the output at shift, in the row of a texture
static char find_component(const volatile unsigned int *row, int shift) {
    int high = 0, between = 0;
    for (int column = 0; column < COMPONENTS; column++) {
        const unsigned int first = (row[column * COLUMN] >> shift) & 0xFF;
        for (int y = 0; y < ROW; y++)
            for (int x = 0; x < COLUMN; x++)
                if (((row[y * SIZE + column * COLUMN + x] >> shift) & 0xFF) != first)
                    return '!';
        if (first == 0xFF)
            high |= 1 << column;
        else if (first != 0)
            between = 1;
    }
    if (between)
        return '?';
    switch (high) {
    case 0: return '0';
    case 1: return 'R';
    case 2: return 'G';
    case 4: return 'B';
    case 8: return 'A';
    case 15: return '1';
    default: return '?';
    }
}

static void print_orders(const format_case *format, const char *surface, const char *source,
                         const volatile unsigned int *output) {
    const char *const *names = format->texture_orders == MAX_ORDERS ? four_names : three_names;
    for (int i = 0; i < format->texture_orders; i++) {
        const volatile unsigned int *row = output + i * ROW * SIZE;
        char line[128];
        const int length = sceClibSnprintf(line, sizeof(line), "%s_%s surface as %s, %s: %c%c%c%c\n", format->name,
                                           surface, names[i], source, find_component(row, 0), find_component(row, 8),
                                           find_component(row, 16), find_component(row, 24));
        test_output(line, length);
    }
}

static void run_case(const format_case *format, int order, volatile unsigned char *memory) {
    volatile unsigned char *surface = memory, *copy = memory + PIXELS * 4;
    volatile unsigned int *output = (volatile unsigned int *)(memory + 2 * PIXELS * 4);
    volatile unsigned int *copy_output = output + PIXELS;
    // No component of these pixels is 0 or 1
    for (int i = 0; i < 2 * PIXELS; i++)
        output[i] = 0x55555555;

    const char *name = format->texture_orders == MAX_ORDERS ? four_names[order] : three_names[order];
    const unsigned int swizzle = format->texture_orders == MAX_ORDERS ? four_colors[order] : three_colors[order];
    int error = begin_scene(surface, (SceGxmColorFormat)(format->color | swizzle), format->wide);
    if (error == 0) {
        for (int i = 0; i < COMPONENTS; i++)
            render_rect(format->wide ? wide_color_program : color_program, i * COLUMN, 0, (i + 1) * COLUMN, SIZE, 0.5f,
                        0xFFu << (i * 8));
        error = render_end_surface();
    }
    if (error == 0)
        error = sample_orders(format, surface, output);
    for (int i = 0; i < PIXELS * format->bytes; i++)
        copy[i] = surface[i];
    if (error == 0)
        error = sample_orders(format, copy, copy_output);
    PRINTF(error, "%s_%s: scenes", format->name, name);
    if (error < 0)
        return;
    print_orders(format, name, "drawn", output);
    print_orders(format, name, "copied", copy_output);
    for (int i = 0; i < COMPONENTS; i++) {
        const volatile unsigned char *bytes = surface + i * COLUMN * format->bytes;
        unsigned int pixel = 0;
        for (int b = 0; b < format->bytes; b++)
            pixel |= (unsigned int)bytes[b] << (b * 8);
        PRINTF(pixel, "%s_%s: %c in memory", format->name, name, "RGBA"[i]);
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    color_program = render_color_program(NULL);
    texture_program = render_texture_program(NULL);
    int cases = 0;
    for (unsigned int i = 0; i < COUNT(formats); i++)
        cases += formats[i].color_orders;
    // The surface, its copy and an output for each
    const unsigned int case_bytes = 4 * PIXELS * 4;
    int error = 0;
    wide_color_program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    const int has_programs = color_program != NULL && wide_color_program != NULL && texture_program != NULL;
    PRINT("create the programs", has_programs ? 0 : -1);
    volatile unsigned char *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, cases * case_bytes, &error);
    PRINT("allocate the memory", error);
    if (created < 0 || !has_programs || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(formats); i++) {
        for (int order = 0; order < formats[i].color_orders; order++) {
            run_case(&formats[i], order, memory);
            memory += case_bytes;
        }
    }
    test_exit();
    return 0;
}
