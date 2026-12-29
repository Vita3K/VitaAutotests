// Where the levels of PVRT textures are in memory. A level has one block or more, whatever its size is, and its blocks
// start again after the last one, so the texels at its sides have a part of the color of the other side. The color of
// block i is i, in 5 bits of red. Every level is drawn on its own with point filters, one pixel for each texel, and the
// red of all texels is printed.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SURFACE_WIDTH 64
#define SURFACE_HEIGHT 32
#define BLOCKS 32

// vitasdk has a stub for it but no prototype
int sceGxmTextureSetLodMin(SceGxmTexture *texture, unsigned int lodMin);

static const struct {
    const char *name;
    SceGxmTextureFormat format;
    // The bits that say that both colors have no alpha
    unsigned int opaque;
} formats[] = {
    { "PVRT2BPP", SCE_GXM_TEXTURE_FORMAT_PVRT2BPP_ABGR, 0x80008000 },
    { "PVRT4BPP", SCE_GXM_TEXTURE_FORMAT_PVRT4BPP_ABGR, 0x80008000 },
    { "PVRTII2BPP", SCE_GXM_TEXTURE_FORMAT_PVRTII2BPP_ABGR, 0x80000000 },
    { "PVRTII4BPP", SCE_GXM_TEXTURE_FORMAT_PVRTII4BPP_ABGR, 0x80000000 },
};

static const struct {
    unsigned int width, height, mip_count;
} sizes[] = { { 16, 16, 5 }, { 32, 8, 4 }, { 8, 32, 4 } };

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned int *pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          SURFACE_WIDTH * SURFACE_HEIGHT * 4, &error);
    PRINT("make the surface memory", error);
    SceGxmFragmentProgram *program = render_texture_program(NULL);
    SceGxmRenderTarget *target = NULL;
    PRINT("make the render target", render_create_target(SURFACE_WIDTH, SURFACE_HEIGHT, &target));
    if (pixels == NULL || program == NULL || target == NULL)
        test_exit();
    SceGxmColorSurface surface;
    PRINT("make the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SURFACE_WIDTH,
                                 SURFACE_HEIGHT, SURFACE_WIDTH, (void *)pixels));

    for (unsigned int f = 0; f < sizeof(formats) / sizeof(formats[0]); f++) {
        unsigned int *blocks = render_texture_memory(BLOCKS * 8);
        if (blocks == NULL)
            test_exit();
        for (unsigned int i = 0; i < BLOCKS; i++) {
            blocks[i * 2] = 0;
            blocks[i * 2 + 1] = formats[f].opaque | i << 26 | i << 10;
        }
        for (unsigned int s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
            const unsigned int width = sizes[s].width, height = sizes[s].height;
            SceGxmTexture textures[5];
            for (unsigned int level = 0; level < sizes[s].mip_count; level++) {
                error = sceGxmTextureInitSwizzled(&textures[level], blocks, formats[f].format, width, height,
                                                  sizes[s].mip_count);
                sceGxmTextureSetMinFilter(&textures[level], SCE_GXM_TEXTURE_FILTER_POINT);
                sceGxmTextureSetMagFilter(&textures[level], SCE_GXM_TEXTURE_FILTER_POINT);
                sceGxmTextureSetLodBias(&textures[level], 0);
                sceGxmTextureSetLodMin(&textures[level], level);
            }
            PRINTF(error, "%s, %ux%u", formats[f].name, width, height);
            for (int i = 0; i < SURFACE_WIDTH * SURFACE_HEIGHT; i++)
                pixels[i] = 0;
            render_begin_surface(target, NULL, &surface, NULL, SURFACE_WIDTH, SURFACE_HEIGHT);
            unsigned int left = 0;
            for (unsigned int level = 0; level < sizes[s].mip_count; level++) {
                const unsigned int right = left + (width >> level);
                render_textured_rect(program, &textures[level], left, 0, right, height >> level, 0, 0, 1, 1);
                left = right;
            }
            PRINTF(render_end_surface(), "%s, %ux%u, draw", formats[f].name, width, height);
            left = 0;
            for (unsigned int level = 0; level < sizes[s].mip_count; level++) {
                for (unsigned int y = 0; y < height >> level; y++) {
                    char line[128];
                    int length = sceClibSnprintf(line, sizeof(line), "level %u, row %2u:", level, y);
                    for (unsigned int x = 0; x < width >> level; x++)
                        length += sceClibSnprintf(line + length, sizeof(line) - length, " %02x",
                                                  pixels[y * SURFACE_WIDTH + left + x] & 0xFF);
                    length += sceClibSnprintf(line + length, sizeof(line) - length, "\n");
                    test_output(line, length);
                }
                left += width >> level;
            }
        }
    }
    test_exit();
    return 0;
}
