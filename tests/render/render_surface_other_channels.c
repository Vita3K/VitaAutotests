// Which channels a scene stores in the signed and the 16 bit color formats that keep another channel than the first
// ones. The formats with the first channels and with two halves are there to compare.
//
// The surface is linear and has 32 by 32 pixels, cleared to zero. A scene draws four columns of 8 pixels: one with only
// red at 1 and the other channels at 0, then one with only green, only blue and only alpha. Then the CPU writes a value
// to all pixels and a scene draws only the right half, so the left half has to stay.
// The test prints a pixel of each column and of both halves.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 32
#define PIXELS (SIZE * SIZE)
#define COLUMN (SIZE / 4)
#define BLOCK_SIZE (64 * 1024)
// As two halves, the largest one is over 100
#define WRITTEN 0x56781234
#define COUNT(array) (int)(sizeof(array) / sizeof((array)[0]))

enum { CHAR4, USHORT2, SHORT2, HALF2, OUTPUTS };

static const SceGxmOutputRegisterFormat outputs[OUTPUTS] = {
    SCE_GXM_OUTPUT_REGISTER_FORMAT_CHAR4,
    SCE_GXM_OUTPUT_REGISTER_FORMAT_USHORT2,
    SCE_GXM_OUTPUT_REGISTER_FORMAT_SHORT2,
    SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF2,
};

#define FORMAT(name, bytes, output) { #name, SCE_GXM_COLOR_FORMAT_##name, bytes, output }
static const struct {
    const char *name;
    SceGxmColorFormat format;
    int bytes, output;
} formats[] = {
    FORMAT(S8_R, 1, CHAR4),    FORMAT(S8_A, 1, CHAR4),    FORMAT(S8S8_GR, 2, CHAR4), FORMAT(S8S8_RA, 2, CHAR4),
    FORMAT(S8S8_AR, 2, CHAR4), FORMAT(U16_R, 2, USHORT2), FORMAT(U16_G, 2, USHORT2), FORMAT(S16_R, 2, SHORT2),
    FORMAT(S16_G, 2, SHORT2),  FORMAT(F16_R, 2, HALF2),   FORMAT(F16_G, 2, HALF2),   FORMAT(F16F16_GR, 4, HALF2),
    FORMAT(F16F16_RG, 4, HALF2),
};

static const char *const channels[] = { "red", "green", "blue", "alpha" };

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *programs[OUTPUTS];
static volatile unsigned char *pixels;

static unsigned int pixel(int x, int bytes) {
    unsigned int value = 0;
    for (int i = 0; i < bytes; i++)
        value |= (unsigned int)pixels[(4 * SIZE + x) * bytes + i] << (8 * i);
    return value;
}

static void fill(int bytes, unsigned int value) {
    for (int i = 0; i < PIXELS * bytes; i++)
        pixels[i] = value >> (8 * (i % bytes));
}

static int begin(const SceGxmColorSurface *surface) {
    return render_begin_surface(target, NULL, surface, NULL, SIZE, SIZE);
}

static void run_case(int format) {
    const char *name = formats[format].name;
    const int bytes = formats[format].bytes, output = formats[format].output;
    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, formats[format].format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                       SIZE, (void *)pixels);
    PRINTF(error, "%s: initialize the surface", name);
    if (error < 0)
        return;

    fill(bytes, 0);
    error = begin(&surface);
    if (error == 0) {
        for (int i = 0; i < 4; i++)
            render_rect(programs[output], i * COLUMN, 0, (i + 1) * COLUMN, SIZE, 0.5f, 0xFFu << (i * 8));
        error = render_end_surface();
    }
    PRINTF(error, "%s: draw the channels", name);
    for (int i = 0; i < 4; i++)
        PRINTF(pixel(i * COLUMN + COLUMN / 2, bytes), "%s: only %s", name, channels[i]);

    fill(bytes, WRITTEN);
    error = begin(&surface);
    if (error == 0) {
        render_rect(programs[output], SIZE / 2, 0, SIZE, SIZE, 0.5f, 0xFFFFFFFF);
        error = render_end_surface();
    }
    PRINTF(error, "%s, over memory: draw", name);
    PRINTF(pixel(4, bytes), "%s, over memory: not drawn", name);
    PRINTF(pixel(SIZE - 4, bytes), "%s, over memory: drawn", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    int made = 1;
    for (int i = 0; i < OUTPUTS; i++) {
        programs[i] = render_color_program_output(NULL, outputs[i], &error);
        made &= programs[i] != NULL;
    }
    PRINT("make the programs", made);
    if (pixels == NULL || created < 0 || !made)
        test_exit();

    for (int i = 0; i < COUNT(formats); i++)
        run_case(i);
    test_exit();
    return 0;
}
