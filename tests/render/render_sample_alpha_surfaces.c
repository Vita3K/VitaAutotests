// Which components a texture gives to the shader for each component order of a U8 or U8U8 surface, also the orders with
// alpha, and for each order of a texture with the same size of a pixel.
//
// Every surface is linear and has 32 by 32 pixels. A scene draws four columns of 8 pixels on it: one with only red at 1
// and the other components at 0, then one with only green, only blue and only alpha. Another scene draws a texture of
// it over an A8B8G8R8 output, 1:1 with point filters. Then the CPU copies the surface to other memory, and a third
// scene does the same with the copy.
// The orders R and GR are left out, they don't give a shader all four components.
// The test prints the output of the four columns, and whether the copy gives the same.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 32
#define PIXELS (SIZE * SIZE)
#define COLUMN (SIZE / 4)
#define BLOCK_SIZE (64 * 1024)
#define COUNT(array) (int)(sizeof(array) / sizeof((array)[0]))

typedef struct order {
    const char *name;
    unsigned int format;
} order;

static const order one_colors[]
    = { { "U8_R", SCE_GXM_COLOR_FORMAT_U8_R }, { "U8_A", SCE_GXM_COLOR_FORMAT_U8_A } };
static const order two_colors[] = {
    { "U8U8_GR", SCE_GXM_COLOR_FORMAT_U8U8_GR },
    { "U8U8_RG", SCE_GXM_COLOR_FORMAT_U8U8_RG },
    { "U8U8_RA", SCE_GXM_COLOR_FORMAT_U8U8_RA },
    { "U8U8_AR", SCE_GXM_COLOR_FORMAT_U8U8_AR },
};
static const order one_textures[] = {
    { "000R", SCE_GXM_TEXTURE_FORMAT_U8_000R }, { "111R", SCE_GXM_TEXTURE_FORMAT_U8_111R },
    { "RRRR", SCE_GXM_TEXTURE_FORMAT_U8_RRRR }, { "0RRR", SCE_GXM_TEXTURE_FORMAT_U8_0RRR },
    { "1RRR", SCE_GXM_TEXTURE_FORMAT_U8_1RRR }, { "R000", SCE_GXM_TEXTURE_FORMAT_U8_R000 },
    { "R111", SCE_GXM_TEXTURE_FORMAT_U8_R111 },
};
static const order two_textures[] = {
    { "00GR", SCE_GXM_TEXTURE_FORMAT_U8U8_00GR }, { "GRRR", SCE_GXM_TEXTURE_FORMAT_U8U8_GRRR },
    { "RGGG", SCE_GXM_TEXTURE_FORMAT_U8U8_RGGG }, { "GRGR", SCE_GXM_TEXTURE_FORMAT_U8U8_GRGR },
    { "00RG", SCE_GXM_TEXTURE_FORMAT_U8U8_00RG },
};

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_program, *texture_program;
static volatile unsigned char *surface_memory, *copy;
static volatile unsigned int *output;

static int begin_scene(volatile void *memory, SceGxmColorFormat format) {
    SceGxmColorSurface surface;
    const int error = sceGxmColorSurfaceInit(&surface, format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                             SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                             SIZE, SIZE, SIZE, (void *)memory);
    return error < 0 ? error : render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
}

// Gives one pixel of each column
static int sample(const volatile void *memory, unsigned int format, unsigned int columns[4]) {
    SceGxmTexture texture;
    const int init
        = sceGxmTextureInitLinear(&texture, (const void *)memory, (SceGxmTextureFormat)format, SIZE, SIZE, 0);
    if (init < 0)
        return init;
    sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    const int begin = begin_scene(output, SCE_GXM_COLOR_FORMAT_A8B8G8R8);
    if (begin < 0)
        return begin;
    render_textured_rect(texture_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
    const int end = render_end_surface();
    for (int i = 0; i < 4; i++)
        columns[i] = output[SIZE * 4 + i * COLUMN + COLUMN / 2];
    return end;
}

static void run_case(const order *color, int bytes, const order *textures, int count) {
    int error = begin_scene(surface_memory, (SceGxmColorFormat)color->format);
    if (error == 0) {
        for (int i = 0; i < 4; i++)
            render_rect(color_program, i * COLUMN, 0, (i + 1) * COLUMN, SIZE, 0.5f, 0xFFu << (i * 8));
        error = render_end_surface();
    }
    PRINTF(error, "%s: draw", color->name);
    unsigned int drawn[8][4];
    for (int i = 0; i < count && error == 0; i++)
        error = sample(surface_memory, textures[i].format, drawn[i]);
    for (int i = 0; i < PIXELS * bytes; i++)
        copy[i] = surface_memory[i];
    for (int i = 0; i < count && error == 0; i++) {
        unsigned int copied[4];
        error = sample(copy, textures[i].format, copied);
        if (error < 0)
            break;
        int same = 1;
        for (int j = 0; j < 4; j++)
            same &= copied[j] == drawn[i][j];
        char line[128];
        const int length = sceClibSnprintf(line, sizeof(line), "%s as %s: %08X %08X %08X %08X, %s\n", color->name,
                                           textures[i].name, drawn[i][0], drawn[i][1], drawn[i][2], drawn[i][3],
                                           same ? "the copy too" : "the copy differs");
        test_output(line, length);
    }
    PRINTF(error, "%s: draw the textures", color->name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    surface_memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    color_program = render_color_program(NULL);
    texture_program = render_texture_program(NULL);
    if (surface_memory == NULL || created < 0 || color_program == NULL || texture_program == NULL)
        test_exit();
    copy = surface_memory + PIXELS * 4;
    output = (volatile unsigned int *)(copy + PIXELS * 4);

    for (int i = 0; i < COUNT(one_colors); i++)
        run_case(&one_colors[i], 1, one_textures, COUNT(one_textures));
    for (int i = 0; i < COUNT(two_colors); i++)
        run_case(&two_colors[i], 2, two_textures, COUNT(two_textures));
    test_exit();
    return 0;
}
