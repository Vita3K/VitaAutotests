// What a scene stores in the 8 bit color formats that keep alpha without all the colors, and which part of the blend
// info and of the color mask counts for them. The formats with red and with green and red are there to compare.
//
// The surface is linear and has 32 by 32 pixels. Each scene draws BACKGROUND over all of it without blending, and then
// SOURCE over the right half with one of the modes. The test prints a pixel of both halves. No result is close to the
// middle between two integers, so the precision of the blending doesn't count.
// Last, the CPU writes a value to all pixels and a scene draws only the right half, so the left half has to stay.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 32
#define HEIGHT 32
#define BLOCK_SIZE (64 * 1024)
#define BACKGROUND 0x60509030
#define SOURCE 0x40A02080
#define WRITTEN 0x1234

#define F(name) SCE_GXM_BLEND_FACTOR_##name
#define FN(name) SCE_GXM_BLEND_FUNC_##name
#define MASK(name) SCE_GXM_COLOR_MASK_##name

static const struct {
    const char *name;
    SceGxmColorFormat format;
    int bytes;
} formats[] = {
    { "U8_R", SCE_GXM_COLOR_FORMAT_U8_R, 1 },       { "U8_A", SCE_GXM_COLOR_FORMAT_U8_A, 1 },
    { "U8U8_GR", SCE_GXM_COLOR_FORMAT_U8U8_GR, 2 }, { "U8U8_RA", SCE_GXM_COLOR_FORMAT_U8U8_RA, 2 },
    { "U8U8_AR", SCE_GXM_COLOR_FORMAT_U8U8_AR, 2 },
};
#define FORMATS (int)(sizeof(formats) / sizeof(formats[0]))

static const struct {
    const char *name;
    SceGxmBlendInfo info;
} modes[] = {
    { "no blending", { MASK(ALL), FN(NONE), FN(NONE), F(ONE), F(ZERO), F(ONE), F(ZERO) } },
    { "largest color, smallest alpha", { MASK(ALL), FN(MAX), FN(MIN), F(ONE), F(ONE), F(ONE), F(ONE) } },
    { "smallest color, largest alpha", { MASK(ALL), FN(MIN), FN(MAX), F(ONE), F(ONE), F(ONE), F(ONE) } },
    { "colors added, alpha kept", { MASK(ALL), FN(ADD), FN(ADD), F(ONE), F(ONE), F(ZERO), F(ONE) } },
    { "times the source alpha", { MASK(ALL), FN(ADD), FN(ADD), F(SRC_ALPHA), F(ZERO), F(SRC_ALPHA), F(ZERO) } },
    { "times the old alpha", { MASK(ALL), FN(ADD), FN(ADD), F(DST_ALPHA), F(ZERO), F(DST_ALPHA), F(ZERO) } },
    { "times the old color", { MASK(ALL), FN(ADD), FN(ADD), F(DST_COLOR), F(ZERO), F(DST_COLOR), F(ZERO) } },
    { "only red", { MASK(R), FN(NONE), FN(NONE), F(ONE), F(ZERO), F(ONE), F(ZERO) } },
    { "only green", { MASK(G), FN(NONE), FN(NONE), F(ONE), F(ZERO), F(ONE), F(ZERO) } },
    { "only alpha", { MASK(A), FN(NONE), FN(NONE), F(ONE), F(ZERO), F(ONE), F(ZERO) } },
};
#define MODES (int)(sizeof(modes) / sizeof(modes[0]))

static volatile unsigned char *pixels;

static unsigned int pixel(int x, int y, int bytes) {
    const volatile unsigned char *p = pixels + (y * WIDTH + x) * bytes;
    return bytes == 2 ? p[0] | p[1] << 8 : p[0];
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the surface memory", error);
    SceGxmRenderTarget *target;
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    SceGxmFragmentProgram *opaque = render_color_program(NULL), *programs[MODES];
    int made = opaque != NULL;
    for (int i = 0; i < MODES; i++) {
        programs[i] = render_color_program(&modes[i].info);
        made &= programs[i] != NULL;
    }
    PRINT("make the programs", made);
    if (pixels == NULL || created < 0 || !made)
        test_exit();

    for (int i = 0; i < FORMATS; i++) {
        const char *name = formats[i].name;
        const int bytes = formats[i].bytes;
        SceGxmColorSurface surface;
        const int init = sceGxmColorSurfaceInit(&surface, formats[i].format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                                SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                                WIDTH, HEIGHT, WIDTH, (void *)pixels);
        PRINTF(init, "%s: initialize the surface", name);
        if (init < 0)
            continue;
        for (int mode = 0; mode < MODES; mode++) {
            const int begin = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
            if (begin >= 0) {
                render_rect(opaque, 0, 0, WIDTH, HEIGHT, 0.5f, BACKGROUND);
                render_rect(programs[mode], WIDTH / 2, 0, WIDTH, HEIGHT, 0.5f, SOURCE);
            }
            const int end = render_end_surface();
            PRINTF(begin < 0 ? begin : end, "%s, %s: draw", name, modes[mode].name);
            PRINTF(pixel(4, 4, bytes), "%s, %s: background", name, modes[mode].name);
            PRINTF(pixel(WIDTH - 4, 4, bytes), "%s, %s: drawn", name, modes[mode].name);
        }
        for (int j = 0; j < WIDTH * HEIGHT; j++) {
            pixels[j * bytes] = WRITTEN & 0xFF;
            if (bytes == 2)
                pixels[j * bytes + 1] = WRITTEN >> 8;
        }
        const int begin = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
        if (begin >= 0)
            render_rect(opaque, WIDTH / 2, 0, WIDTH, HEIGHT, 0.5f, SOURCE);
        const int end = render_end_surface();
        PRINTF(begin < 0 ? begin : end, "%s, over memory: draw", name);
        PRINTF(pixel(4, 4, bytes), "%s, over memory: not drawn", name);
        PRINTF(pixel(WIDTH - 4, 4, bytes), "%s, over memory: drawn", name);
    }
    test_exit();
    return 0;
}
