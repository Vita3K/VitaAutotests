// How colors of half floats are stored in a SE5M9M9M9 surface, for zero, small numbers, large ones, and ones whose
// lowest bits don't fit.
//
// Each program loads the four half floats of its color with integer instructions, and draws one pixel of a linear
// surface with a HALF4 output. Alpha is 1, the format doesn't keep it. It prints the pixels in memory.
// Then the CPU writes other pixels to the second row, and a second scene draws only the last pixel of the surface, so
// it loads and stores the first two rows. It prints them again.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "shader_code.h"
#include "test.h"

#define WIDTH 32
#define HEIGHT 32
#define BLOCK_SIZE (64 * 1024)
#define ONE 0x3C00

static const struct {
    const char *name;
    unsigned short red, green, blue;
} colors[] = {
    { "0, 0, 0", 0, 0, 0 },
    { "2^-24, 0, 0", 0x0001, 0, 0 },
    { "2^-17, 0, 0", 0x0080, 0, 0 },
    { "2^-16, 0, 0", 0x0100, 0, 0 },
    { "2^-15, 0, 0", 0x0200, 0, 0 },
    { "2^-14, 0, 0", 0x0400, 0, 0 },
    { "2^-13, 0, 0", 0x0800, 0, 0 },
    { "2^-15, 2^-15, 2^-15", 0x0200, 0x0200, 0x0200 },
    { "2^-17, 2^-16, 2^-15", 0x0080, 0x0100, 0x0200 },
    { "2^-17, 2^-16, 2^-14", 0x0080, 0x0100, 0x0400 },
    { "2^-14, 2^-13, 2^-12", 0x0400, 0x0800, 0x0C00 },
    { "1, 0, 0", ONE, 0, 0 },
    { "0, 1, 0", 0, ONE, 0 },
    { "0, 0, 1", 0, 0, ONE },
    { "1, 1, 1", ONE, ONE, ONE },
    { "1, 1/2, 1/256", ONE, 0x3800, 0x1C00 },
    { "1, 1/512, 1/1024", ONE, 0x1800, 0x1400 },
    { "1 + 1/1024, 0, 0", 0x3C01, 0, 0 },
    { "1 + 3/1024, 0, 0", 0x3C03, 0, 0 },
    { "2 - 1/1024, 0, 0", 0x3FFF, 0, 0 },
    { "65504, 0, 0", 0x7BFF, 0, 0 },
    { "65504, 1, 256", 0x7BFF, ONE, 0x5C00 },
    { "-1, 0, 0", 0xBC00, 0, 0 },
    { "-1, 1, -65504", 0xBC00, ONE, 0xFBFF },
    { "-1, -1, -1", 0xBC00, 0xBC00, 0xBC00 },
    { "infinity, 0, 0", 0x7C00, 0, 0 },
    { "infinity, 1, 65504", 0x7C00, ONE, 0x7BFF },
};
#define COLORS ((int)(sizeof(colors) / sizeof(colors[0])))

// Written by the CPU: the exponent is in the highest 5 bits, and red in the lowest 9
static const unsigned int written[] = {
    0x00000000, 0x00000001, 0x00000080, 0x000000FF, 0x00000100, 0x00000101, 0x000001FF, 0x00020100, 0x04020100,
    0x08000000, 0x08000001, 0x08000080, 0x08000100, 0x08000180, 0x08010080, 0x10000001, 0x10000040, 0x10000080,
    0x12010100, 0x18000040, 0x20000100, 0x80000000, 0x80000001, 0x80000080, 0xF80001FF, 0xFFFFFFFF,
};
#define WRITTEN ((int)(sizeof(written) / sizeof(written[0])))

static shader_code shaders[COLORS];

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned int *words = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the surface memory", error);
    SceGxmRenderTarget *target;
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    if (words == NULL || created < 0)
        test_exit();

    SceGxmFragmentProgram *programs[COLORS];
    for (int i = 0; i < COLORS; i++) {
        shader_begin(&shaders[i]);
        shader_load(&shaders[i], 0, colors[i].red | (unsigned int)colors[i].green << 16);
        shader_load(&shaders[i], 1, colors[i].blue | (unsigned int)ONE << 16);
        programs[i] = shader_end(&shaders[i], SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
        if (programs[i] == NULL) {
            PRINTF(error, "make the program of %s", colors[i].name);
            test_exit();
        }
    }

    for (int i = 0; i < WIDTH * HEIGHT; i++)
        words[i] = 0x5A5A5A5A;
    SceGxmColorSurface surface;
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_SE5M9M9M9_BGR, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, WIDTH,
                                            HEIGHT, WIDTH, (void *)words);
    PRINT("initialize the surface", init);
    if (init < 0)
        test_exit();
    const int begin = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
    if (begin >= 0) {
        for (int i = 0; i < COLORS; i++)
            render_rect(programs[i], i, 0, i + 1, 1, 0.5f, 0xFFFFFFFF);
    }
    const int end = render_end_surface();
    PRINT("draw", begin < 0 ? begin : end);
    for (int i = 0; i < COLORS; i++)
        PRINTF(words[i], "%s", colors[i].name);

    volatile unsigned int *second_row = words + WIDTH;
    for (int i = 0; i < WRITTEN; i++)
        second_row[i] = written[i];
    const int again = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
    if (again >= 0)
        render_rect(programs[0], WIDTH - 1, HEIGHT - 1, WIDTH, HEIGHT, 0.5f, 0xFFFFFFFF);
    const int ended = render_end_surface();
    PRINT("draw the last pixel", again < 0 ? again : ended);
    for (int i = 0; i < COLORS; i++)
        PRINTF(words[i], "%s, after the second scene", colors[i].name);
    for (int i = 0; i < WRITTEN; i++)
        PRINTF(second_row[i], "%08X, after the second scene", written[i]);
    test_exit();
    return 0;
}
