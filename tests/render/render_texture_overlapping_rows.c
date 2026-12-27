// A linear strided texture that is twice as wide as its stride, so the right half of a row is the left half of the next
// one, and the right half of the last row is past the height times the stride.
//
// Each texture has 32 by 32 texels and a stride of 16 texels. Every half row in memory has one color, red, green and
// blue in turns, or green, blue and alpha for the formats that have it, so each half has another color than its
// neighbours. The memory after the last one is 0. A scene draws the texture 1:1 with point filtering over an A8B8G8R8
// surface. It prints how many pixels have the color of their half row, for all rows and for the last one.
// Then the CPU writes 0 to the half row that only the last row has, and another scene draws the texture again. It
// prints how many pixels are the same as before, and how many of the others are the ones of that half row.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "test.h"

#define SIZE 32
#define STRIDE (SIZE / 2)
#define HALVES (SIZE + 1)
#define COLORS 3
#define BLOCK_SIZE (64 * 1024)

// The texels of the three colors, and the pixels of the surface they give
static const struct {
    const char *name;
    SceGxmTextureFormat format;
    int bytes;
    unsigned int texels[COLORS], pixels[COLORS];
} formats[] = {
    { "U8U8U8U8_ABGR", SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 4,
      { 0x0000FF00, 0x00FF0000, 0xFF000000 }, { 0x0000FF00, 0x00FF0000, 0xFF000000 } },
    { "U1U5U5U5_ABGR", SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ABGR, 2,
      { 0x03E0, 0x7C00, 0x8000 }, { 0x0000FF00, 0x00FF0000, 0xFF000000 } },
    { "U5U5U5U1_RGBA", SCE_GXM_TEXTURE_FORMAT_U5U5U5U1_RGBA, 2,
      { 0x07C0, 0x003E, 0x0001 }, { 0x0000FF00, 0x00FF0000, 0xFF000000 } },
    { "U2U10U10U10_ABGR", SCE_GXM_TEXTURE_FORMAT_U2U10U10U10_ABGR, 4,
      { 0x000FFC00, 0x3FF00000, 0xC0000000 }, { 0x0000FF00, 0x00FF0000, 0xFF000000 } },
    { "U10U10U10U2_RGBA", SCE_GXM_TEXTURE_FORMAT_U10U10U10U2_RGBA, 4,
      { 0x003FF000, 0x00000FFC, 0x00000003 }, { 0x0000FF00, 0x00FF0000, 0xFF000000 } },
    { "F10F11F11_BGR", SCE_GXM_TEXTURE_FORMAT_F10F11F11_BGR, 4,
      { 0x000003C0, 0x001E0000, 0x78000000 }, { 0xFF0000FF, 0xFF00FF00, 0xFFFF0000 } },
    { "F11F11F10_RGB", SCE_GXM_TEXTURE_FORMAT_F11F11F10_RGB, 4,
      { 0x78000000, 0x000F0000, 0x000001E0 }, { 0xFF0000FF, 0xFF00FF00, 0xFFFF0000 } },
};

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned int *pixels
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the surface memory", error);
    SceGxmRenderTarget *target;
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    SceGxmFragmentProgram *program = render_texture_program(NULL);
    PRINT("make the program", program != NULL ? 0 : -1);
    if (pixels == NULL || created < 0 || program == NULL)
        test_exit();
    SceGxmColorSurface surface;
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                            SIZE, SIZE, (void *)pixels);
    PRINT("initialize the surface", init);
    if (init < 0)
        test_exit();

    for (unsigned int i = 0; i < sizeof(formats) / sizeof(formats[0]); i++) {
        const int bytes = formats[i].bytes;
        unsigned char *texels = render_texture_memory(2 * SIZE * STRIDE * bytes);
        memset(texels, 0, 2 * SIZE * STRIDE * bytes);
        for (int texel = 0; texel < HALVES * STRIDE; texel++)
            memcpy(texels + texel * bytes, &formats[i].texels[texel / STRIDE % COLORS], bytes);
        SceGxmTexture texture;
        const int set
            = sceGxmTextureInitLinearStrided(&texture, texels, formats[i].format, SIZE, SIZE, STRIDE * bytes);
        PRINTF(set, "%s: set up the texture", formats[i].name);
        if (set < 0)
            continue;
        sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);

        for (int pixel = 0; pixel < SIZE * SIZE; pixel++)
            pixels[pixel] = 0x5A5A5A5A;
        const int begin = render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
        if (begin >= 0)
            render_textured_rect(program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
        const int end = render_end_surface();
        PRINTF(begin < 0 ? begin : end, "%s: draw", formats[i].name);
        int right = 0, last_row = 0;
        for (int y = 0; y < SIZE; y++) {
            for (int x = 0; x < SIZE; x++) {
                const int same = pixels[y * SIZE + x] == formats[i].pixels[(y + x / STRIDE) % COLORS];
                right += same;
                last_row += y == SIZE - 1 && same;
            }
        }
        PRINTF(right, "%s: pixels with the color of their half row", formats[i].name);
        PRINTF(last_row, "%s: of these in the last row", formats[i].name);

        static unsigned int before[SIZE * SIZE];
        for (int pixel = 0; pixel < SIZE * SIZE; pixel++)
            before[pixel] = pixels[pixel];
        memset(texels + SIZE * STRIDE * bytes, 0, STRIDE * bytes);
        const int again = render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
        if (again >= 0)
            render_textured_rect(program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
        const int ended = render_end_surface();
        PRINTF(again < 0 ? again : ended, "%s: draw after a write to the end", formats[i].name);
        int kept = 0, changed = 0;
        for (int pixel = 0; pixel < SIZE * SIZE; pixel++) {
            const int same = pixels[pixel] == before[pixel];
            kept += same;
            changed += !same && pixel >= SIZE * SIZE - STRIDE;
        }
        PRINTF(kept, "%s: pixels that are the same", formats[i].name);
        PRINTF(changed, "%s: pixels of the end that changed", formats[i].name);
    }
    test_exit();
    return 0;
}
