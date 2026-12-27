// Draws with a fragment program that reads the color its pixel already has, for many color formats and output formats.
//
// Every surface is linear and has 32 by 32 pixels. A scene fills its left half with red and blue at 1, and its right
// half with green and alpha at 1. Then it draws over the bottom half with a program that flips some bits of its output
// registers, which have the color of the pixel when it starts. There is one such program for each output format, and it
// draws to all the surfaces with that format one after the other, also to ones with other pixel sizes.
// The test prints a pixel of each quarter of the surface as it is in memory, and whether each quarter has one color.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "shader_code.h"
#include "test.h"

#define SIZE 32
#define HALF (SIZE / 2)
#define SURFACE_BYTES (SIZE * SIZE * 8)
#define COUNT(array) (int)(sizeof(array) / sizeof((array)[0]))

// The program header: the flags, and where it has the offset of the block with the type and the count of the outputs
#define SHADER_FLAGS 0x14
#define SHADER_FLAG_OUTPUT 0x2040
#define SHADER_FLAG_READS_OUTPUT 0x80
#define SHADER_VARYINGS 0x2C
#define SHADER_OUTPUT_TYPE 10
#define SHADER_OUTPUT_COUNT 11

enum { UCHAR4, CHAR4, USHORT2, SHORT2, HALF2, HALF4, OUTPUTS };

static const struct {
    const char *name;
    SceGxmOutputRegisterFormat format;
    SceGxmParameterType type;
    unsigned char count;
    // The bits that the program flips in the first output register, which has red and green of HALF4
    unsigned int flipped;
} outputs[OUTPUTS] = {
    // The colors of UCHAR4 and HALF4 stay 0 and 1, which every format stores without rounding
    { "UCHAR4", SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_PARAMETER_TYPE_U8, 4, 0xFF00FFFF },
    { "CHAR4", SCE_GXM_OUTPUT_REGISTER_FORMAT_CHAR4, SCE_GXM_PARAMETER_TYPE_S8, 4, 0x695A3C0F },
    { "USHORT2", SCE_GXM_OUTPUT_REGISTER_FORMAT_USHORT2, SCE_GXM_PARAMETER_TYPE_U16, 2, 0x56781234 },
    { "SHORT2", SCE_GXM_OUTPUT_REGISTER_FORMAT_SHORT2, SCE_GXM_PARAMETER_TYPE_S16, 2, 0x56781234 },
    // 1 turns into 0.5 or 0.25, and 0 into a small number
    { "HALF2", SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF2, SCE_GXM_PARAMETER_TYPE_F16, 2, 0x08000400 },
    { "HALF4", SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, SCE_GXM_PARAMETER_TYPE_F16, 4, 0x3C003C00 },
};

#define SURFACE(name, output, bytes) { #name, SCE_GXM_COLOR_FORMAT_##name, output, bytes }
static const struct {
    const char *name;
    SceGxmColorFormat format;
    int output, bytes;
} surfaces[] = {
    SURFACE(U8U8U8U8_ABGR, UCHAR4, 4), SURFACE(U8U8U8U8_ARGB, UCHAR4, 4),
    SURFACE(U8_R, UCHAR4, 1),          SURFACE(U8_A, UCHAR4, 1),
    SURFACE(U8U8_GR, UCHAR4, 2),       SURFACE(U8U8_RA, UCHAR4, 2),
    SURFACE(U5U6U5_BGR, UCHAR4, 2),    SURFACE(U4U4U4U4_ABGR, UCHAR4, 2),
    SURFACE(U1U5U5U5_ABGR, UCHAR4, 2), SURFACE(S8S8S8S8_ABGR, CHAR4, 4),
    SURFACE(S8_R, CHAR4, 1),           SURFACE(S8_A, CHAR4, 1),
    SURFACE(S8S8_GR, CHAR4, 2),        SURFACE(S8S8_RA, CHAR4, 2),
    SURFACE(U16U16_GR, USHORT2, 4),    SURFACE(U16_R, USHORT2, 2),
    SURFACE(U16_G, USHORT2, 2),        SURFACE(S16S16_GR, SHORT2, 4),
    SURFACE(S16_R, SHORT2, 2),         SURFACE(S16_G, SHORT2, 2),
    SURFACE(F16F16_GR, HALF2, 4),      SURFACE(F16_R, HALF2, 2),
    SURFACE(F16_G, HALF2, 2),          SURFACE(F16F16F16F16_ABGR, HALF4, 8),
    SURFACE(U2F10F10F10_ABGR, HALF4, 4), SURFACE(F10F11F11_BGR, HALF4, 4),
    SURFACE(U2U10U10U10_ABGR, HALF4, 4),
    // The first one again, after its program has drawn to surfaces with other formats
    SURFACE(U8U8U8U8_ABGR, UCHAR4, 4),
};

static SceGxmRenderTarget *target;
static shader_code shaders[OUTPUTS];
static SceGxmFragmentProgram *fill_programs[OUTPUTS], *flip_programs[OUTPUTS];

// o0 ^= value, an XOR with each half of the value
static void shader_flip_output(shader_code *shader, unsigned int value) {
    for (int half = 0; half < 2; half++) {
        const unsigned long long bits = half ? value >> 16 : value & 0xFFFF;
        shader_add(shader, 0x5881000160000000ull | ((unsigned long long)(half * 16) << 38) | ((bits >> 14) << 36) |
                               (((bits >> 7) & 0x7F) << 14) | (bits & 0x7F));
    }
}

static SceGxmFragmentProgram *flip_program(int output, int *error) {
    shader_code *shader = &shaders[output];
    shader_begin(shader);
    shader_flip_output(shader, outputs[output].flipped);
    shader_make(shader);
    unsigned int flags, varyings;
    memcpy(&flags, shader->program + SHADER_FLAGS, sizeof(flags));
    flags |= SHADER_FLAG_OUTPUT | SHADER_FLAG_READS_OUTPUT;
    memcpy(shader->program + SHADER_FLAGS, &flags, sizeof(flags));
    memcpy(&varyings, shader->program + SHADER_VARYINGS, sizeof(varyings));
    varyings += SHADER_VARYINGS;
    shader->program[varyings + SHADER_OUTPUT_TYPE] = outputs[output].type;
    shader->program[varyings + SHADER_OUTPUT_COUNT] = outputs[output].count;
    return render_color_program_from((const SceGxmProgram *)shader->program, outputs[output].format, error);
}

static int draw(int i, volatile unsigned char *memory) {
    const int output = surfaces[i].output;
    const SceGxmOutputRegisterSize size
        = output == HALF4 ? SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT : SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT;
    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, surfaces[i].format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, size, SIZE, SIZE, SIZE, (void *)memory);
    if (error == 0)
        error = render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
    if (error < 0)
        return error;
    render_rect(fill_programs[output], 0, 0, HALF, SIZE, 0.5f, 0x00FF00FF);
    render_rect(fill_programs[output], HALF, 0, SIZE, SIZE, 0.5f, 0xFF00FF00);
    render_rect(flip_programs[output], 0, HALF, SIZE, SIZE, 0.5f, 0);
    return render_end_surface();
}

static void print_pixels(int i, const volatile unsigned char *memory) {
    static const char *const quarters[] = { "top left", "top right", "bottom left", "bottom right" };
    const int bytes = surfaces[i].bytes;
    int same = 1;
    for (int q = 0; q < COUNT(quarters); q++) {
        const int x0 = (q & 1) * HALF, y0 = (q >> 1) * HALF;
        const volatile unsigned char *pixel = memory + (y0 * SIZE + x0) * bytes;
        for (int y = y0; y < y0 + HALF; y++)
            for (int b = 0; b < HALF * bytes; b++)
                same &= memory[(y * SIZE + x0) * bytes + b] == pixel[b % bytes];
        char line[96];
        int length = sceClibSnprintf(line, sizeof(line), "%s, %s: ", surfaces[i].name, quarters[q]);
        // The highest byte first
        for (int b = bytes - 1; b >= 0; b--)
            length += sceClibSnprintf(line + length, sizeof(line) - length, "%02X", pixel[b]);
        length += sceClibSnprintf(line + length, sizeof(line) - length, "\n");
        test_output(line, length);
    }
    PRINTF(same, "%s: each quarter has one color", surfaces[i].name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    int has_programs = 1;
    for (int i = 0; i < OUTPUTS; i++) {
        int error = 0;
        fill_programs[i] = render_color_program_output(NULL, outputs[i].format, &error);
        if (error == 0)
            flip_programs[i] = flip_program(i, &error);
        PRINTF(error, "create the programs with %s output", outputs[i].name);
        has_programs &= fill_programs[i] != NULL && flip_programs[i] != NULL;
    }
    int error = 0;
    volatile unsigned char *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                           COUNT(surfaces) * SURFACE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (created < 0 || !has_programs || memory == NULL)
        test_exit();

    for (int i = 0; i < COUNT(surfaces); i++) {
        volatile unsigned char *surface = memory + i * SURFACE_BYTES;
        for (int b = 0; b < SURFACE_BYTES; b++)
            surface[b] = 0x55;
        const int drawn = draw(i, surface);
        PRINTF(drawn, "%s with %s: draw", surfaces[i].name, outputs[surfaces[i].output].name);
        if (drawn == 0)
            print_pixels(i, surface);
    }
    test_exit();
    return 0;
}
