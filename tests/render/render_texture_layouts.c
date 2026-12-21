// Where the GPU reads the texels of tiled and swizzled textures. Each texture is U8U8U8U8_ABGR, and
// the texel at memory index i holds i in its red and green bytes, 0x5A in blue and 0xFF in alpha.
// The texture is drawn with point sampling over a linear A8B8G8R8 surface of its size, so pixel
// (x, y) of the surface holds the memory index the GPU read for texel (x, y). The cases:
// - tiled 64x64, 96x64 and 40x40 (a width that isn't a multiple of 32), 32x32 tiles
// - swizzled 16x16, 64x32 and 32x64
// - swizzled arbitrary 48x24, whose memory has the size rounded up to powers of two, 64x32
// For each case: the init result, the render result, how many pixels match each model, and the
// index read for a few texels.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define MAX_SIZE 128
#define SURFACE_BLOCK_SIZE (MAX_SIZE * MAX_SIZE * 4)
#define FILL 0x5A5A5A5Au

enum texture_kind { KIND_TILED, KIND_SWIZZLED, KIND_SWIZZLED_ARBITRARY };

struct layout_case {
    const char *name;
    enum texture_kind kind;
    unsigned int width;
    unsigned int height;
};

static const struct layout_case cases[] = {
    { "tiled 64x64", KIND_TILED, 64, 64 },
    { "tiled 96x64", KIND_TILED, 96, 64 },
    { "tiled 40x40", KIND_TILED, 40, 40 },
    { "swizzled 16x16", KIND_SWIZZLED, 16, 16 },
    { "swizzled 64x32", KIND_SWIZZLED, 64, 32 },
    { "swizzled 32x64", KIND_SWIZZLED, 32, 64 },
    { "swizzled arbitrary 48x24", KIND_SWIZZLED_ARBITRARY, 48, 24 },
};

static unsigned int next_power_of_two(unsigned int x) {
    unsigned int p = 1;
    while (p < x)
        p <<= 1;
    return p;
}

// Spreads the low 16 bits of x to the even bits
static unsigned int spread_bits(unsigned int x) {
    x &= 0xFFFF;
    x = (x | (x << 8)) & 0x00FF00FF;
    x = (x | (x << 4)) & 0x0F0F0F0F;
    x = (x | (x << 2)) & 0x33333333;
    x = (x | (x << 1)) & 0x55555555;
    return x;
}

// Morton order with y in bit 0 over squares of the smaller side, one square after the other
static unsigned int morton(unsigned int x, unsigned int y, unsigned int width, unsigned int height) {
    const unsigned int side = width < height ? width : height;
    unsigned int bits = 0;
    while ((1u << bits) < side)
        bits++;
    const unsigned int square = (x >> bits) | (y >> bits);
    return (square << (2 * bits)) | (spread_bits(x & (side - 1)) << 1) | spread_bits(y & (side - 1));
}

// 32x32 tiles with their texels in rows, tiles_per_row tiles a row
static unsigned int tiled(unsigned int x, unsigned int y, unsigned int tiles_per_row) {
    return (((y / 32) * tiles_per_row + x / 32) << 10) | ((y % 32) << 5) | (x % 32);
}

// The memory index the GPU read for pixel (x, y), from the red and green bytes
static unsigned int read_index(const volatile unsigned int *surface, unsigned int stride, unsigned int x,
                               unsigned int y) {
    return surface[y * stride + x] & 0xFFFF;
}

static void run_case(const struct layout_case *lc, SceGxmFragmentProgram *program, volatile unsigned int *surface_mem) {
    // The memory a texture of this kind takes, in texels
    unsigned int memory_width = lc->width, memory_height = lc->height;
    if (lc->kind == KIND_TILED) {
        memory_width = (lc->width + 31) & ~31u;
        memory_height = (lc->height + 31) & ~31u;
    } else if (lc->kind == KIND_SWIZZLED_ARBITRARY) {
        memory_width = next_power_of_two(lc->width);
        memory_height = next_power_of_two(lc->height);
    }
    const unsigned int texels = memory_width * memory_height;
    unsigned int *data = render_texture_memory(texels * 4);
    if (data == NULL) {
        PRINTF(-1, "%s: texture memory", lc->name);
        return;
    }
    for (unsigned int i = 0; i < texels; i++)
        data[i] = 0xFF5A0000u | (i & 0xFFFF);

    SceGxmTexture texture;
    int init;
    if (lc->kind == KIND_TILED)
        init = sceGxmTextureInitTiled(&texture, data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, lc->width, lc->height, 0);
    else if (lc->kind == KIND_SWIZZLED)
        init = sceGxmTextureInitSwizzled(&texture, data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, lc->width, lc->height,
                                         0);
    else
        init = sceGxmTextureInitSwizzledArbitrary(&texture, data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, lc->width,
                                                  lc->height, 0);
    PRINTF(init, "%s: init", lc->name);
    if (init < 0)
        return;
    sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);

    for (unsigned int i = 0; i < SURFACE_BLOCK_SIZE / 4; i++)
        surface_mem[i] = FILL;
    SceGxmColorSurface surface;
    const int surface_init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                                    SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                                    lc->width, lc->height, MAX_SIZE, (void *)surface_mem);
    // Printed only when it fails, so a run where it works prints nothing for it
    if (surface_init < 0)
        PRINTF(surface_init, "%s: surface init", lc->name);
    SceGxmRenderTarget *target = NULL;
    const int created = render_create_target(lc->width, lc->height, &target);
    PRINTF(created, "%s: make the render target", lc->name);
    if (surface_init < 0 || created < 0) {
        if (created >= 0)
            sceGxmDestroyRenderTarget(target);
        return;
    }
    render_begin_surface(target, NULL, &surface, NULL, lc->width, lc->height);
    render_textured_rect(program, &texture, 0, 0, lc->width, lc->height, 0, 0, 1, 1);
    PRINTF(render_end_surface(), "%s: render", lc->name);
    sceGxmDestroyRenderTarget(target);

    int tiled_up = 0, tiled_down = 0, by_memory = 0, linear = 0;
    for (unsigned int y = 0; y < lc->height; y++) {
        for (unsigned int x = 0; x < lc->width; x++) {
            const unsigned int index = read_index(surface_mem, MAX_SIZE, x, y);
            tiled_up += index == (tiled(x, y, (lc->width + 31) / 32) & 0xFFFF);
            tiled_down += index == (tiled(x, y, lc->width / 32) & 0xFFFF);
            by_memory += index == (morton(x, y, memory_width, memory_height) & 0xFFFF);
            linear += index == ((y * lc->width + x) & 0xFFFF);
        }
    }
    if (lc->kind == KIND_TILED) {
        PRINTF(tiled_up, "%s: texels where tiles in rows of the width rounded up to 32 put them", lc->name);
        PRINTF(tiled_down, "%s: texels where tiles in rows of the width rounded down to 32 put them", lc->name);
    } else {
        PRINTF(by_memory, "%s: texels where Morton order over the memory size put them", lc->name);
    }
    PRINTF(linear, "%s: texels where rows of the width put them", lc->name);
    static const unsigned int probes[][2] = { { 1, 0 }, { 0, 1 }, { 31, 0 }, { 32, 0 }, { 0, 32 }, { 33, 1 }, { 39, 39 } };
    for (unsigned int p = 0; p < sizeof(probes) / sizeof(probes[0]); p++) {
        const unsigned int x = probes[p][0], y = probes[p][1];
        if (x < lc->width && y < lc->height)
            PRINTF(read_index(surface_mem, MAX_SIZE, x, y), "%s: index read for (%u, %u)", lc->name, x, y);
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    volatile unsigned int *surface_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                               SURFACE_BLOCK_SIZE, &error);
    PRINT("make the surface memory", error);
    SceGxmFragmentProgram *program = render_texture_program(NULL);
    PRINT("make the texture program", program == NULL ? -1 : 0);
    if (surface_mem == NULL || program == NULL)
        test_exit();

    for (unsigned int c = 0; c < sizeof(cases) / sizeof(cases[0]); c++)
        run_case(&cases[c], program, surface_mem);

    test_exit();
    return 0;
}
