// How the GPU filters YUV textures with linear filters. All texels have the same Y, and V changes in the middle of the
// texture, so the red of a pixel tells the V that it got. In the 4:2:0 formats 2x2 texels share a V, in the packed
// 4:2:2 ones two texels of a row do. A texture has 32x32 texels. It is drawn with one pixel for each texel and with
// two, once with a change from the left to the right and once from the top to the bottom.
// A line has the red of the pixels around the middle.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define TEXELS 32
#define SURFACE_SIZE 64
#define Y 128
#define LOW_V 108
#define HIGH_V 148

static unsigned char *texels;
static volatile unsigned int *pixels;
static SceGxmColorSurface surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

enum direction { ACROSS, DOWN };

// The V of the texel at (x, y)
static unsigned char texel_v(enum direction direction, int x, int y) {
    return (direction == ACROSS ? x : y) < TEXELS / 2 ? LOW_V : HIGH_V;
}

// Two planes with U before V
static void write_planar(enum direction direction) {
    for (int i = 0; i < TEXELS * TEXELS; i++)
        texels[i] = Y;
    unsigned char *chroma = texels + TEXELS * TEXELS;
    for (int y = 0; y < TEXELS; y += 2) {
        for (int x = 0; x < TEXELS; x += 2) {
            chroma[y / 2 * TEXELS + x] = 128;
            chroma[y / 2 * TEXELS + x + 1] = texel_v(direction, x, y);
        }
    }
}

// V, Y, U, Y
static void write_packed(enum direction direction) {
    for (int y = 0; y < TEXELS; y++) {
        for (int x = 0; x < TEXELS; x += 2) {
            unsigned char *pair = texels + (y * TEXELS + x) * 2;
            pair[0] = texel_v(direction, x, y);
            pair[1] = pair[3] = Y;
            pair[2] = 128;
        }
    }
}

static void run(const char *name, SceGxmTextureFormat format, SceGxmTextureFilter filter, enum direction direction,
                int scale) {
    SceGxmTexture texture;
    int error = sceGxmTextureInitLinear(&texture, texels, format, TEXELS, TEXELS, 0);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(&texture, filter);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&texture, filter);
    if (error == 0)
        error = render_begin_surface(target, NULL, &surface, NULL, SURFACE_SIZE, SURFACE_SIZE);
    if (error == 0) {
        render_textured_rect(program, &texture, 0, 0, TEXELS * scale, TEXELS * scale, 0, 0, 1, 1);
        error = render_end_surface();
    }
    char line[160];
    int length = sceClibSnprintf(line, sizeof(line), "%s, %s, %s, scale %d: %X,", name,
                                 filter == SCE_GXM_TEXTURE_FILTER_LINEAR ? "linear" : "point",
                                 direction == ACROSS ? "across" : "down", scale, (unsigned int)error);
    for (int i = -5; i < 5; i++) {
        const int place = TEXELS / 2 * scale + i;
        const unsigned int color = direction == ACROSS ? pixels[20 * SURFACE_SIZE + place]
                                                       : pixels[place * SURFACE_SIZE + 20];
        length += sceClibSnprintf(line + length, sizeof(line) - length, " %u", color & 0xFF);
    }
    length += sceClibSnprintf(line + length, sizeof(line) - length, "\n");
    test_output(line, length);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SURFACE_SIZE * SURFACE_SIZE * 4, &error);
    PRINT("make the memory", error);
    texels = render_texture_memory(TEXELS * TEXELS * 2);
    PRINT("make the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SURFACE_SIZE,
                                 SURFACE_SIZE, SURFACE_SIZE, (void *)pixels));
    PRINT("make the render target", render_create_target(SURFACE_SIZE, SURFACE_SIZE, &target));
    program = render_texture_program(NULL);
    if (pixels == NULL || texels == NULL || target == NULL || program == NULL)
        test_exit();

    for (int direction = ACROSS; direction <= DOWN; direction++) {
        for (int scale = 1; scale <= 2; scale++) {
            for (int linear = 0; linear < 2; linear++) {
                const SceGxmTextureFilter filter =
                    linear ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT;
                write_planar(direction);
                run("YVU420P2", SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC0, filter, direction, scale);
                write_packed(direction);
                run("YUYV422", SCE_GXM_TEXTURE_FORMAT_YUYV422_CSC0, filter, direction, scale);
            }
        }
    }

    test_exit();
    return 0;
}
