// The texels that the GPU makes of PVRT blocks. Each format has one texture with 32 blocks of random bits, which is
// drawn with point filters, one pixel for each texel, and printed with all four components.
// Word 0 of a block has the bits of the texels, word 1 has two colors and three bits that say how the block works.
// Bit 0 chooses between two kinds of texels. The colors of PVRT each have a bit that says they have no alpha, bits 15
// and 31. Those of PVRTII share bit 31, and bit 15 says that they aren't mixed with the colors of the next blocks.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SURFACE_SIZE 32
#define BLOCKS 32

static const struct {
    const char *name;
    SceGxmTextureFormat format;
    unsigned int width, height;
} formats[] = {
    { "PVRT2BPP", SCE_GXM_TEXTURE_FORMAT_PVRT2BPP_ABGR, 32, 32 },
    { "PVRT4BPP", SCE_GXM_TEXTURE_FORMAT_PVRT4BPP_ABGR, 32, 16 },
    { "PVRTII2BPP", SCE_GXM_TEXTURE_FORMAT_PVRTII2BPP_ABGR, 32, 32 },
    { "PVRTII4BPP", SCE_GXM_TEXTURE_FORMAT_PVRTII4BPP_ABGR, 32, 16 },
};

static unsigned int next_random(unsigned int *state) {
    unsigned int x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *state = x;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned int *pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          SURFACE_SIZE * SURFACE_SIZE * 4, &error);
    PRINT("make the surface memory", error);
    SceGxmFragmentProgram *program = render_texture_program(NULL);
    SceGxmRenderTarget *target = NULL;
    PRINT("make the render target", render_create_target(SURFACE_SIZE, SURFACE_SIZE, &target));
    if (pixels == NULL || program == NULL || target == NULL)
        test_exit();
    SceGxmColorSurface surface;
    PRINT("make the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SURFACE_SIZE,
                                 SURFACE_SIZE, SURFACE_SIZE, (void *)pixels));

    // Every kind of block appears in each format with these
    unsigned int random = 2024;
    for (unsigned int f = 0; f < sizeof(formats) / sizeof(formats[0]); f++) {
        const unsigned int width = formats[f].width, height = formats[f].height;
        unsigned int *blocks = render_texture_memory(BLOCKS * 8);
        if (blocks == NULL)
            test_exit();
        for (unsigned int i = 0; i < BLOCKS * 2; i++)
            blocks[i] = next_random(&random);
        SceGxmTexture texture;
        PRINTF(sceGxmTextureInitSwizzled(&texture, blocks, formats[f].format, width, height, 0), "%s texture",
               formats[f].name);
        sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
        sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
        for (int i = 0; i < SURFACE_SIZE * SURFACE_SIZE; i++)
            pixels[i] = 0;
        render_begin_surface(target, NULL, &surface, NULL, SURFACE_SIZE, SURFACE_SIZE);
        render_textured_rect(program, &texture, 0, 0, width, height, 0, 0, 1, 1);
        PRINTF(render_end_surface(), "%s draw", formats[f].name);
        for (unsigned int y = 0; y < height; y++) {
            char line[400];
            int length = sceClibSnprintf(line, sizeof(line), "row %2u:", y);
            for (unsigned int x = 0; x < width; x++)
                length += sceClibSnprintf(line + length, sizeof(line) - length, " %08x", pixels[y * SURFACE_SIZE + x]);
            length += sceClibSnprintf(line + length, sizeof(line) - length, "\n");
            test_output(line, length);
        }
    }
    test_exit();
    return 0;
}
