// The old alpha as a blend factor in 8 bit color formats, also in the ones that don't keep alpha: a pixel has one until
// the end of the scene.
//
// The surface is linear and has 32 by 32 pixels. One scene for each format draws BACKGROUND over all of it without
// blending, and then SOURCE times the old alpha over the right half. The test prints a pixel of both halves.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 32
#define HEIGHT 32
#define BLOCK_SIZE (64 * 1024)
#define BACKGROUND 0x60509030
#define SOURCE 0x40A02080

static const struct {
    const char *name;
    SceGxmColorFormat format;
    int bytes;
} formats[] = {
    { "U8_R", SCE_GXM_COLOR_FORMAT_U8_R, 1 },       { "U8_A", SCE_GXM_COLOR_FORMAT_U8_A, 1 },
    { "U8U8_GR", SCE_GXM_COLOR_FORMAT_U8U8_GR, 2 }, { "U8U8_RG", SCE_GXM_COLOR_FORMAT_U8U8_RG, 2 },
    { "U8U8_RA", SCE_GXM_COLOR_FORMAT_U8U8_RA, 2 }, { "U8U8_AR", SCE_GXM_COLOR_FORMAT_U8U8_AR, 2 },
    { "U8U8U8_BGR", SCE_GXM_COLOR_FORMAT_U8U8U8_BGR, 3 },
};

static volatile unsigned char *pixels;

static unsigned int pixel(int x, int y, int bytes) {
    unsigned int value = 0;
    for (int i = 0; i < bytes; i++)
        value |= pixels[(y * WIDTH + x) * bytes + i] << (i * 8);
    return value;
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
    static const SceGxmBlendInfo times_old_alpha = {
        .colorMask = SCE_GXM_COLOR_MASK_ALL,
        .colorFunc = SCE_GXM_BLEND_FUNC_ADD,
        .alphaFunc = SCE_GXM_BLEND_FUNC_ADD,
        .colorSrc = SCE_GXM_BLEND_FACTOR_DST_ALPHA,
        .colorDst = SCE_GXM_BLEND_FACTOR_ZERO,
        .alphaSrc = SCE_GXM_BLEND_FACTOR_DST_ALPHA,
        .alphaDst = SCE_GXM_BLEND_FACTOR_ZERO,
    };
    SceGxmFragmentProgram *opaque = render_color_program(NULL), *blended = render_color_program(&times_old_alpha);
    if (pixels == NULL || created < 0 || opaque == NULL || blended == NULL)
        test_exit();

    for (unsigned int i = 0; i < sizeof(formats) / sizeof(formats[0]); i++) {
        const char *name = formats[i].name;
        SceGxmColorSurface surface;
        const int init = sceGxmColorSurfaceInit(&surface, formats[i].format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                                SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                                WIDTH, HEIGHT, WIDTH, (void *)pixels);
        PRINTF(init, "%s: initialize the surface", name);
        if (init < 0)
            continue;
        const int begin = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
        if (begin >= 0) {
            render_rect(opaque, 0, 0, WIDTH, HEIGHT, 0.5f, BACKGROUND);
            render_rect(blended, WIDTH / 2, 0, WIDTH, HEIGHT, 0.5f, SOURCE);
        }
        const int end = render_end_surface();
        PRINTF(begin < 0 ? begin : end, "%s: draw", name);
        PRINTF(pixel(4, 4, formats[i].bytes), "%s: background", name);
        PRINTF(pixel(WIDTH - 4, 4, formats[i].bytes), "%s: times the old alpha", name);
    }
    test_exit();
    return 0;
}
