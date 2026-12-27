// What a texture gives of a surface with a signed or a 16 bit color format, also of the ones that keep another channel
// than the first ones.
//
// Every surface is linear and has 32 by 32 pixels. A scene draws four columns of 8 pixels on it: one with only red at 1
// and the other channels at 0, then one with only green, only blue and only alpha. Another scene draws a texture of it
// over an F16F16F16F16 output, 1:1 with point filters. Then the CPU copies the surface to other memory, and a third
// scene does the same with the copy. The shader reads 32 bit floats, and the output gets the bits of red and green.
// The test prints red and green of the four columns, and whether the copy gives the same.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "shader_code.h"
#include "test.h"

#define SIZE 32
#define PIXELS (SIZE * SIZE)
#define COLUMN (SIZE / 4)
#define COPY (PIXELS * 4)
#define OUTPUT (2 * COPY)
#define BLOCK_SIZE (64 * 1024)
#define COUNT(array) (int)(sizeof(array) / sizeof((array)[0]))

enum { CHAR4, USHORT2, SHORT2, HALF2, OUTPUTS };

static const SceGxmOutputRegisterFormat outputs[OUTPUTS] = {
    SCE_GXM_OUTPUT_REGISTER_FORMAT_CHAR4,
    SCE_GXM_OUTPUT_REGISTER_FORMAT_USHORT2,
    SCE_GXM_OUTPUT_REGISTER_FORMAT_SHORT2,
    SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF2,
};

typedef struct texture_format {
    const char *name;
    unsigned int format;
} texture_format;

#define COLOR(name, base, components, output) \
    { #name, SCE_GXM_COLOR_FORMAT_##name, SCE_GXM_TEXTURE_BASE_FORMAT_##base, components, output }
static const struct {
    const char *name;
    SceGxmColorFormat format;
    unsigned int base;
    int components, output;
} colors[] = {
    COLOR(S8_R, S8, 1, CHAR4),       COLOR(S8_A, S8, 1, CHAR4),       COLOR(S8S8_GR, S8S8, 2, CHAR4),
    COLOR(S8S8_RG, S8S8, 2, CHAR4),  COLOR(S8S8_RA, S8S8, 2, CHAR4),  COLOR(S8S8_AR, S8S8, 2, CHAR4),
    COLOR(U16_R, U16, 1, USHORT2),   COLOR(U16_G, U16, 1, USHORT2),   COLOR(S16_R, S16, 1, SHORT2),
    COLOR(S16_G, S16, 1, SHORT2),    COLOR(F16_R, F16, 1, HALF2),     COLOR(F16_G, F16, 1, HALF2),
};
static const texture_format one_component[] = {
    { "000R", SCE_GXM_TEXTURE_SWIZZLE1_000R },
    { "111R", SCE_GXM_TEXTURE_SWIZZLE1_111R },
    { "0RRR", SCE_GXM_TEXTURE_SWIZZLE1_0RRR },
    { "R000", SCE_GXM_TEXTURE_SWIZZLE1_R000 },
};
static const texture_format two_components[] = {
    { "00GR", SCE_GXM_TEXTURE_SWIZZLE2_00GR },
    { "00RG", SCE_GXM_TEXTURE_SWIZZLE2_00RG },
    { "GRRR", SCE_GXM_TEXTURE_SWIZZLE2_GRRR },
    { "RGGG", SCE_GXM_TEXTURE_SWIZZLE2_RGGG },
};

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_programs[OUTPUTS], *texture_program;
static volatile unsigned char *memory;

static int begin_scene(volatile void *pixels, SceGxmColorFormat format, SceGxmOutputRegisterSize size) {
    SceGxmColorSurface surface;
    const int error
        = sceGxmColorSurfaceInit(&surface, format, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE, size,
                                 SIZE, SIZE, SIZE, (void *)pixels);
    return error < 0 ? error : render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
}

// Gives red and green of one pixel of each column
static int sample(const volatile void *pixels, unsigned int format, unsigned int columns[4][2]) {
    volatile unsigned int *output = (volatile unsigned int *)(memory + OUTPUT);
    SceGxmTexture texture;
    int error = sceGxmTextureInitLinear(&texture, (const void *)pixels, (SceGxmTextureFormat)format, SIZE, SIZE, 0);
    if (error < 0)
        return error;
    sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    error = begin_scene(output, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR, SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT);
    if (error < 0)
        return error;
    render_textured_rect(texture_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
    error = render_end_surface();
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 2; j++)
            columns[i][j] = output[(SIZE * 4 + i * COLUMN + COLUMN / 2) * 2 + j];
    }
    return error;
}

static void run_case(int color) {
    const char *name = colors[color].name;
    const int bytes = colors[color].components * (colors[color].output == CHAR4 ? 1 : 2);
    const texture_format *textures = colors[color].components == 1 ? one_component : two_components;
    int error = begin_scene(memory, colors[color].format, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT);
    if (error == 0) {
        for (int i = 0; i < 4; i++)
            render_rect(color_programs[colors[color].output], i * COLUMN, 0, (i + 1) * COLUMN, SIZE, 0.5f,
                        0xFFu << (i * 8));
        error = render_end_surface();
    }
    PRINTF(error, "%s: draw", name);
    unsigned int drawn[COUNT(one_component)][4][2];
    for (int i = 0; i < COUNT(one_component) && error == 0; i++)
        error = sample(memory, colors[color].base | textures[i].format, drawn[i]);
    for (int i = 0; i < PIXELS * bytes; i++)
        memory[COPY + i] = memory[i];
    for (int i = 0; i < COUNT(one_component) && error == 0; i++) {
        unsigned int copied[4][2];
        error = sample(memory + COPY, colors[color].base | textures[i].format, copied);
        if (error < 0)
            break;
        int same = 1;
        for (int j = 0; j < 4; j++)
            same &= copied[j][0] == drawn[i][j][0] && copied[j][1] == drawn[i][j][1];
        char line[160];
        const int length = sceClibSnprintf(
            line, sizeof(line), "%s as %s: %08X %08X, %08X %08X, %08X %08X, %08X %08X, %s\n", name, textures[i].name,
            drawn[i][0][0], drawn[i][0][1], drawn[i][1][0], drawn[i][1][1], drawn[i][2][0], drawn[i][2][1],
            drawn[i][3][0], drawn[i][3][1], same ? "the copy too" : "the copy differs");
        test_output(line, length);
    }
    PRINTF(error, "%s: draw the textures", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    static shader_code shader;
    texture_program = shader_texture(&shader, SHADER_READ_FLOAT, &error);
    int made = texture_program != NULL;
    for (int i = 0; i < OUTPUTS; i++) {
        color_programs[i] = render_color_program_output(NULL, outputs[i], &error);
        made &= color_programs[i] != NULL;
    }
    PRINT("make the programs", made);
    if (memory == NULL || created < 0 || !made)
        test_exit();

    for (int i = 0; i < COUNT(colors); i++)
        run_case(i);
    test_exit();
    return 0;
}
