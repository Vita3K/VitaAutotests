// Where the GPU finds the blocks of compressed textures in memory, and the texels inside a block.
// Block i of each texture has two colors, which both hold i, and each texel of it has the first or the
// second one, as a pattern says that is the same for every block:
// - UBC1, UBC2 and UBC3: i in red and green, the first color has all of blue and the second none.
//   The alpha of UBC2 is the number of the texel in its block, the one of UBC3 has a pattern of its own
// - UBC4 and SBC4: i in the low bits of red, the first value has the highest bit too
// - UBC5 and SBC5: the same in red and in green, green with a pattern of its own
// - PVRT: like UBC1. The colors of neighbor blocks run into each other, so only the texel in the
//   middle of a block has the block's own red and green
// The texture is drawn with point sampling over a linear A8B8G8R8 surface of its size. Blocks are in
// Morton order over the texture's size in blocks. A swizzled arbitrary texture has the memory of a
// texture with its size rounded up to powers of two.
// For each case: the init result, the render result, how many texels don't have what the model says,
// and the block read for a few places.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define MAX_SIZE 64
#define SURFACE_BLOCK_SIZE (MAX_SIZE * MAX_SIZE * 4)
#define FILL 0x5A5A5A5Au

// Bit t is set when texel t of a block has the second color, x in the low bits of t. A block of 4 by 4
// texels takes the low 16 bits. None of them looks the same turned, flipped or with x and y swapped.
#define PATTERN 0x9B532D71u
// The same for the alpha of UBC3 and the green of UBC5 and SBC5
#define SECOND_PATTERN 0xC536u

enum block_kind { KIND_UBC1, KIND_UBC2, KIND_UBC3, KIND_UBC4, KIND_SBC4, KIND_UBC5, KIND_SBC5, KIND_PVRT, KIND_PVRTII };

struct block_case {
    const char *name;
    enum block_kind kind;
    SceGxmTextureFormat format;
    int arbitrary;
    unsigned int width;
    unsigned int height;
    // The size of a block in texels, all are 4 texels high
    unsigned int block_width;
    unsigned int block_size;
};

static const struct block_case cases[] = {
    { "UBC1 32x32", KIND_UBC1, SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR, 0, 32, 32, 4, 8 },
    { "UBC2 32x32", KIND_UBC2, SCE_GXM_TEXTURE_FORMAT_UBC2_ABGR, 0, 32, 32, 4, 16 },
    { "UBC3 32x32", KIND_UBC3, SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR, 0, 32, 32, 4, 16 },
    { "UBC4 32x32", KIND_UBC4, SCE_GXM_TEXTURE_FORMAT_UBC4_000R, 0, 32, 32, 4, 8 },
    { "SBC4 32x32", KIND_SBC4, SCE_GXM_TEXTURE_FORMAT_SBC4_000R, 0, 32, 32, 4, 8 },
    { "UBC5 32x32", KIND_UBC5, SCE_GXM_TEXTURE_FORMAT_UBC5_00GR, 0, 32, 32, 4, 16 },
    { "SBC5 32x32", KIND_SBC5, SCE_GXM_TEXTURE_FORMAT_SBC5_00GR, 0, 32, 32, 4, 16 },
    { "PVRT2BPP 32x32", KIND_PVRT, SCE_GXM_TEXTURE_FORMAT_PVRT2BPP_ABGR, 0, 32, 32, 8, 8 },
    { "PVRT4BPP 32x32", KIND_PVRT, SCE_GXM_TEXTURE_FORMAT_PVRT4BPP_ABGR, 0, 32, 32, 4, 8 },
    { "PVRTII2BPP 32x32", KIND_PVRTII, SCE_GXM_TEXTURE_FORMAT_PVRTII2BPP_ABGR, 0, 32, 32, 8, 8 },
    { "PVRTII4BPP 32x32", KIND_PVRTII, SCE_GXM_TEXTURE_FORMAT_PVRTII4BPP_ABGR, 0, 32, 32, 4, 8 },
    { "UBC1 64x16", KIND_UBC1, SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR, 0, 64, 16, 4, 8 },
    { "UBC3 16x64", KIND_UBC3, SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR, 0, 16, 64, 4, 16 },
    { "PVRT2BPP 64x16", KIND_PVRT, SCE_GXM_TEXTURE_FORMAT_PVRT2BPP_ABGR, 0, 64, 16, 8, 8 },
    { "PVRT4BPP 64x32", KIND_PVRT, SCE_GXM_TEXTURE_FORMAT_PVRT4BPP_ABGR, 0, 64, 32, 4, 8 },
    { "UBC1 arbitrary 48x24", KIND_UBC1, SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR, 1, 48, 24, 4, 8 },
    { "UBC3 arbitrary 24x48", KIND_UBC3, SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR, 1, 24, 48, 4, 16 },
    { "UBC5 arbitrary 20x32", KIND_UBC5, SCE_GXM_TEXTURE_FORMAT_UBC5_00GR, 1, 20, 32, 4, 16 },
};

static unsigned int next_power_of_two(unsigned int x) {
    unsigned int p = 1;
    while (p < x)
        p <<= 1;
    return p;
}

// Morton order with y in bit 0 over squares of the smaller side, one square after the other
static unsigned int morton(unsigned int x, unsigned int y, unsigned int width, unsigned int height) {
    const unsigned int side = width < height ? width : height;
    unsigned int index = 0, bit = 0;
    for (; (1u << bit) < side; bit++)
        index |= (((x >> bit) & 1) << (2 * bit + 1)) | (((y >> bit) & 1) << (2 * bit));
    return index | (((x >> bit) | (y >> bit)) << (2 * bit));
}

// 8 bytes with two colors of 5, 6 and 5 bits
static void write_color_block(unsigned char *block, unsigned int index) {
    const unsigned int color = ((index & 0x1F) << 11) | ((index >> 5) << 5);
    block[0] = (color & 0xFF) | 0x1F;
    block[1] = color >> 8;
    block[2] = color & 0xFF;
    block[3] = color >> 8;
    for (unsigned int t = 0; t < 16; t++)
        block[4 + t / 4] |= ((PATTERN >> t) & 1) << (2 * (t % 4));
}

// 8 bytes with two values of 8 bits
static void write_value_block(unsigned char *block, unsigned int first, unsigned int second, unsigned int pattern) {
    block[0] = first;
    block[1] = second;
    for (unsigned int t = 0; t < 16; t++)
        block[2 + 3 * t / 8] |= ((pattern >> t) & 1) << (3 * t % 8);
}

// 8 bytes with a color of 5, 5 and 4 bits, and one of 5, 5 and 5 bits, both without alpha
static void write_pvrt_block(unsigned int *block, unsigned int index, unsigned int block_width, unsigned int opaque) {
    const unsigned int red = index & 0x1F, green = index >> 5;
    block[0] = PATTERN;
    if (block_width == 4) {
        block[0] = 0;
        for (unsigned int t = 0; t < 16; t++)
            block[0] |= (((PATTERN >> t) & 1) * 3) << (2 * t);
    }
    block[1] = opaque | (red << 26) | (green << 21) | (red << 10) | (green << 5) | (0xF << 1);
}

static void write_block(const struct block_case *bc, unsigned char *block, unsigned int index) {
    switch (bc->kind) {
    case KIND_UBC1:
        write_color_block(block, index);
        break;
    case KIND_UBC2:
        for (unsigned int t = 0; t < 16; t++)
            block[t / 2] |= t << (4 * (t % 2));
        write_color_block(block + 8, index);
        break;
    case KIND_UBC3:
        write_value_block(block, 0xF0, 0x10, SECOND_PATTERN);
        write_color_block(block + 8, index);
        break;
    case KIND_UBC4:
    case KIND_UBC5:
        write_value_block(block, 0x80 | index, index, PATTERN);
        if (bc->kind == KIND_UBC5)
            write_value_block(block + 8, 0x80 | index, index, SECOND_PATTERN);
        break;
    // The highest positive value is 0x7F, which a surface of 8 bits a channel gets as 0xFF
    case KIND_SBC4:
    case KIND_SBC5:
        write_value_block(block, 0x40 | index, index, PATTERN);
        if (bc->kind == KIND_SBC5)
            write_value_block(block + 8, 0x40 | index, index, SECOND_PATTERN);
        break;
    // The colors of PVRT each have a bit that says they have no alpha, the ones of PVRTII share one
    case KIND_PVRT:
        write_pvrt_block((unsigned int *)block, index, bc->block_width, 0x80008000u);
        break;
    case KIND_PVRTII:
        write_pvrt_block((unsigned int *)block, index, bc->block_width, 0x80000000u);
        break;
    }
}

// The block that a pixel of the surface shows
static unsigned int read_block(const struct block_case *bc, unsigned int pixel) {
    const unsigned int red = pixel & 0xFF, green = (pixel >> 8) & 0xFF;
    switch (bc->kind) {
    case KIND_UBC1:
    case KIND_UBC2:
    case KIND_UBC3:
        return (red >> 3) | ((green >> 2) << 5);
    case KIND_PVRT:
    case KIND_PVRTII:
        return (red >> 3) | ((green >> 3) << 5);
    case KIND_UBC4:
    case KIND_UBC5:
        return red & 0x7F;
    default:
        return (red >> 1) & 0x3F;
    }
}

// Whether a pixel of the surface shows the first of its block's two colors
static int is_first(const struct block_case *bc, unsigned int pixel) {
    const int only_values = bc->kind >= KIND_UBC4 && bc->kind <= KIND_SBC5;
    return (pixel >> (only_values ? 7 : 23)) & 1;
}

// Whether the channel that isn't part of the two colors is right for texel t, alpha or the green of UBC5 and SBC5
static int has_rest(const struct block_case *bc, unsigned int pixel, unsigned int t) {
    const unsigned int alpha = pixel >> 24, first = !((SECOND_PATTERN >> t) & 1);
    switch (bc->kind) {
    case KIND_UBC2:
        return alpha == t * 0x11;
    case KIND_UBC3:
        return alpha == (first ? 0xF0 : 0x10);
    case KIND_UBC4:
    case KIND_SBC4:
        return alpha == 0;
    case KIND_UBC5:
    case KIND_SBC5:
        return ((pixel >> 15) & 1) == first;
    default:
        return alpha == 0xFF;
    }
}

static void run_case(const struct block_case *bc, SceGxmFragmentProgram *program, volatile unsigned int *surface_mem) {
    // The memory of the texture, in blocks
    const unsigned int blocks_wide = (bc->arbitrary ? next_power_of_two(bc->width) : bc->width) / bc->block_width;
    const unsigned int blocks_high = (bc->arbitrary ? next_power_of_two(bc->height) : bc->height) / 4;
    const unsigned int blocks = blocks_wide * blocks_high;
    unsigned char *data = render_texture_memory(blocks * bc->block_size);
    if (data == NULL) {
        PRINTF(-1, "%s: texture memory", bc->name);
        return;
    }
    sceClibMemset(data, 0, blocks * bc->block_size);
    for (unsigned int i = 0; i < blocks; i++)
        write_block(bc, data + i * bc->block_size, i);

    SceGxmTexture texture;
    const int init = bc->arbitrary
        ? sceGxmTextureInitSwizzledArbitrary(&texture, data, bc->format, bc->width, bc->height, 0)
        : sceGxmTextureInitSwizzled(&texture, data, bc->format, bc->width, bc->height, 0);
    PRINTF(init, "%s: init", bc->name);
    if (init < 0)
        return;
    sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);

    for (unsigned int i = 0; i < SURFACE_BLOCK_SIZE / 4; i++)
        surface_mem[i] = FILL;
    SceGxmColorSurface surface;
    const int surface_init = sceGxmColorSurfaceInit(
        &surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
        SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, bc->width, bc->height, MAX_SIZE, (void *)surface_mem);
    SceGxmRenderTarget *target = NULL;
    const int created = render_create_target(bc->width, bc->height, &target);
    // Printed only when one fails, so a run where both work prints nothing for them
    if (surface_init < 0 || created < 0) {
        PRINTF(surface_init, "%s: surface init", bc->name);
        PRINTF(created, "%s: make the render target", bc->name);
        return;
    }
    render_begin_surface(target, NULL, &surface, NULL, bc->width, bc->height);
    render_textured_rect(program, &texture, 0, 0, bc->width, bc->height, 0, 0, 1, 1);
    PRINTF(render_end_surface(), "%s: render", bc->name);
    sceGxmDestroyRenderTarget(target);

    const int is_pvrt = bc->kind == KIND_PVRT || bc->kind == KIND_PVRTII;
    int other_block = 0, other_color = 0, other_rest = 0;
    for (unsigned int y = 0; y < bc->height; y++) {
        for (unsigned int x = 0; x < bc->width; x++) {
            const unsigned int pixel = surface_mem[y * MAX_SIZE + x];
            const unsigned int block_x = x % bc->block_width, block_y = y % 4;
            const unsigned int t = block_y * bc->block_width + block_x;
            if (!is_pvrt || (block_x == bc->block_width / 2 && block_y == 2))
                other_block += read_block(bc, pixel) != morton(x / bc->block_width, y / 4, blocks_wide, blocks_high);
            other_color += is_first(bc, pixel) == (int)((PATTERN >> t) & 1);
            other_rest += !has_rest(bc, pixel, t);
        }
    }
    PRINTF(other_block, "%s: texels of another block", bc->name);
    PRINTF(other_color, "%s: texels with the other color of their block", bc->name);
    PRINTF(other_rest, "%s: texels with another %s", bc->name,
           bc->kind == KIND_UBC5 || bc->kind == KIND_SBC5 ? "green" : "alpha");

    static const unsigned int probes[][2] = { { 1, 0 }, { 0, 1 }, { 3, 2 }, { 7, 7 }, { 11, 5 }, { 2, 9 } };
    for (unsigned int p = 0; p < sizeof(probes) / sizeof(probes[0]); p++) {
        const unsigned int x = probes[p][0] * bc->block_width + bc->block_width / 2, y = probes[p][1] * 4 + 2;
        if (x < bc->width && y < bc->height)
            PRINTF(read_block(bc, surface_mem[y * MAX_SIZE + x]), "%s: block in column %u and row %u", bc->name,
                   probes[p][0], probes[p][1]);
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
