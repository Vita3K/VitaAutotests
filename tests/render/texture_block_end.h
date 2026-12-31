// A small texture with 4 bits per texel that ends where its memory block ends, with nothing mapped right after it. All
// texels have one color of the palette, but the last one has another. An implementation that reads more than the
// texture may crash, so each layout has a test of its own, render_texture_block_end_*.
#pragma once

#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

// The GPU reads this memory
#define PAST_END_TYPE SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE
#include "block_past_end.h"

// What the pixel has when a scene doesn't draw it. No texel has this color.
#define NOT_DRAWN 0x12345678
#define SURFACE_SIZE 32

typedef struct Texture {
    SceGxmTextureType type;
    int width, height;
    // Only for textures with a stride
    int stride;
    // How many bytes the texture has, rounded up to the 4 that its address needs. These end where the block ends.
    int size;
    // The byte with the last texel
    int last;
} Texture;

static volatile unsigned int *pixels;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static SceGxmColorSurface surface;

// Makes everything that is needed to draw, then finds the block, because nothing may make a block after it. The test
// ends here when something fails.
static void init(void) {
    const int setup = render_init();
    if (setup < 0) {
        PRINT("set up rendering", setup);
        test_exit();
    }
    int memory_error = 0, program_error = 0;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SURFACE_SIZE * SURFACE_SIZE * 4,
                                   &memory_error);
    program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &program_error);
    const int target_error = render_create_target(SURFACE_SIZE, SURFACE_SIZE, &target);
    int surface_error = memory_error;
    if (pixels != NULL)
        surface_error =
            sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_U8U8U8U8_ABGR, SCE_GXM_COLOR_SURFACE_LINEAR,
                                   SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SURFACE_SIZE,
                                   SURFACE_SIZE, SURFACE_SIZE, (void *)pixels);
    const int made = pixels != NULL && program != NULL && target != NULL && surface_error == 0;
    const int found = made ? past_end_open() : -1;
    if (found == 0)
        test_skip("no block has 64 KiB in no block after it");
    PRINT("set up rendering", setup);
    PRINT("make the surface memory", memory_error);
    PRINT("make the fragment program", program_error);
    PRINT("make the render target", target_error);
    PRINT("make the surface", surface_error);
    if (found < 0)
        test_exit();
    PRINT_NEEDED(sceGxmMapMemory(past_end_block->base, PAST_END_SIZE, SCE_GXM_MEMORY_ATTRIB_READ), "map the block");
}

static int init_texture(SceGxmTexture *texture, const Texture *info, const void *data) {
    const SceGxmTextureFormat format = SCE_GXM_TEXTURE_FORMAT_P4_ABGR;
    switch (info->type) {
    case SCE_GXM_TEXTURE_SWIZZLED:
        return sceGxmTextureInitSwizzled(texture, data, format, info->width, info->height, 0);
    case SCE_GXM_TEXTURE_LINEAR:
        return sceGxmTextureInitLinear(texture, data, format, info->width, info->height, 0);
    default:
        return sceGxmTextureInitLinearStrided(texture, data, format, info->width, info->height, info->stride);
    }
}

// Draws one pixel with the texel at (column, row), and prints its color
static void draw_texel(const SceGxmTexture *texture, const Texture *info, int column, int row, const char *name) {
    const float width = info->width, height = info->height;
    pixels[0] = NOT_DRAWN;
    const int begin_error = render_begin_surface(target, NULL, &surface, NULL, SURFACE_SIZE, SURFACE_SIZE);
    // Without a scene there is nothing to draw to
    if (begin_error == 0)
        render_textured_rect(program, texture, 0, 0, 1, 1, column / width, row / height, (column + 1) / width,
                             (row + 1) / height);
    const int end_error = render_end_surface();
    PRINTF(begin_error != 0 ? begin_error : end_error, "draw the %s texel", name);
    PRINTF(pixels[0], "the %s texel", name);
}

// Puts the texture at the end of the block and draws its first and its last texel
static void draw_at_end(const Texture *info) {
    init();
    unsigned int *palette = render_texture_memory(16 * sizeof(*palette));
    PRINT_NEEDED(palette == NULL, "make the palette");
    for (int i = 0; i < 16; i++)
        palette[i] = 0xFF000000 | i * 0x0F0E0D;
    unsigned char *data = (unsigned char *)past_end_end() - info->size;
    for (int i = 0; i < info->size; i++)
        data[i] = 0x33;
    // The first texel of a byte is in the low bits
    data[info->last] = info->width == 1 ? 0x35 : 0x53;
    SceGxmTexture texture;
    PRINT_NEEDED(init_texture(&texture, info, data), "make the texture");
    PRINT_NEEDED(sceGxmTextureSetPalette(&texture, palette), "set the palette");
    PRINT_NEEDED(sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT), "set the filter");
    // Textures with a stride only have one filter
    if (info->type != SCE_GXM_TEXTURE_LINEAR_STRIDED)
        PRINT_NEEDED(sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT), "set the other filter");
    draw_texel(&texture, info, 0, 0, "first");
    draw_texel(&texture, info, info->width - 1, info->height - 1, "last");
}
