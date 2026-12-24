// Checks what a texture of one layout samples from a surface of another layout in the same memory. Both are
// A8B8G8R8 with 64x64 pixels and a stride of 64, in memory that nothing used before. A scene draws the surface as
// 64 blocks of 8x8 pixels, each in its own color. A second scene samples the same memory as a texture of the other
// layout, with point filtering and 1:1 into a linear output surface. The GPU is waited for after each scene. The
// color of output pixel (x, y) should be the one at the memory index that the texture layout gives (x, y). The
// test prints how many output pixels hold that color, and how many words of the surface memory hold the color of
// the block that their index belongs to in the surface layout.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE_BITS 6
#define SIZE (1u << SIZE_BITS)
#define PIXELS (SIZE * SIZE)
#define BLOCK 8u
#define BLOCKS_A_ROW (SIZE / BLOCK)
#define BLOCKS (BLOCKS_A_ROW * BLOCKS_A_ROW)
// The surface of a pair, then its output
#define PAIR_BYTES (2 * PIXELS * sizeof(unsigned int))

enum layout { LAYOUT_LINEAR, LAYOUT_TILED, LAYOUT_SWIZZLED };

struct layout_pair {
    const char *name;
    enum layout surface;
    enum layout texture;
};

static const struct layout_pair pairs[] = {
    { "linear surface as tiled texture", LAYOUT_LINEAR, LAYOUT_TILED },
    { "tiled surface as linear texture", LAYOUT_TILED, LAYOUT_LINEAR },
    { "linear surface as swizzled texture", LAYOUT_LINEAR, LAYOUT_SWIZZLED },
    { "swizzled surface as linear texture", LAYOUT_SWIZZLED, LAYOUT_LINEAR },
    { "tiled surface as swizzled texture", LAYOUT_TILED, LAYOUT_SWIZZLED },
    { "swizzled surface as tiled texture", LAYOUT_SWIZZLED, LAYOUT_TILED },
};
#define PAIR_COUNT (sizeof(pairs) / sizeof(pairs[0]))

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_program, *texture_program;
// The linear pixel that each memory index of the surface holds
static unsigned short owner[PIXELS];

// Puts bit k of v at bit 2k of the result, for the bits of a coordinate
static unsigned int spread_bits(unsigned int v) {
    unsigned int spread = 0;
    for (unsigned int bit = 0; bit < SIZE_BITS; bit++)
        spread |= ((v >> bit) & 1u) << (2 * bit);
    return spread;
}

// The memory index of pixel (x, y) in a surface or texture of layout. Tiles are 32x32, two a row.
static unsigned int index_of(enum layout layout, unsigned int x, unsigned int y) {
    switch (layout) {
    case LAYOUT_TILED:
        return ((y / 32) * 2 + x / 32) * 1024 + (y % 32) * 32 + x % 32;
    case LAYOUT_SWIZZLED:
        return (spread_bits(x) << 1) | spread_bits(y);
    default:
        return y * SIZE + x;
    }
}

// The color of a block, unique for each of the blocks. Each byte is a value that a copy keeps exactly.
static unsigned int block_color(unsigned int block) {
    return 0xFF000000u | (block << 16) | ((255 - block * 4) << 8) | (block * 4 + 1);
}

// The block that linear pixel p is in
static unsigned int block_of(unsigned int p) {
    return (p / SIZE / BLOCK) * BLOCKS_A_ROW + (p % SIZE) / BLOCK;
}

// Records which linear pixel each memory index of a surface of layout holds
static void map_surface(enum layout layout) {
    for (unsigned int y = 0; y < SIZE; y++)
        for (unsigned int x = 0; x < SIZE; x++)
            owner[index_of(layout, x, y)] = y * SIZE + x;
}

// Sets up an A8B8G8R8 surface of layout over the memory, 64x64 pixels with a stride of 64
static int init_surface(SceGxmColorSurface *surface, volatile unsigned int *memory, enum layout layout) {
    SceGxmColorSurfaceType type = SCE_GXM_COLOR_SURFACE_LINEAR;
    if (layout == LAYOUT_TILED)
        type = SCE_GXM_COLOR_SURFACE_TILED;
    else if (layout == LAYOUT_SWIZZLED)
        type = SCE_GXM_COLOR_SURFACE_SWIZZLED;
    return sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, type, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                  SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE, (void *)memory);
}

// Sets up a texture of layout over the memory, A8B8G8R8 with 64x64 texels, with point filtering
static int init_texture(SceGxmTexture *texture, volatile unsigned int *memory, enum layout layout) {
    const void *data = (const void *)memory;
    int result;
    switch (layout) {
    case LAYOUT_TILED:
        result = sceGxmTextureInitTiled(texture, data, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, SIZE, SIZE, 0);
        break;
    case LAYOUT_SWIZZLED:
        result = sceGxmTextureInitSwizzled(texture, data, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, SIZE, SIZE, 0);
        break;
    default:
        result = sceGxmTextureInitLinear(texture, data, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, SIZE, SIZE, 0);
        break;
    }
    if (result < 0)
        return result;
    result = sceGxmTextureSetMinFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT);
    return result < 0 ? result : sceGxmTextureSetMagFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT);
}

// Draws the 64 blocks into the surface at memory in a scene. Returns the first error or 0.
static int draw_surface(volatile unsigned int *memory, enum layout layout) {
    SceGxmColorSurface surface;
    int result = init_surface(&surface, memory, layout);
    if (result < 0)
        return result;
    result = render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
    if (result < 0)
        return result;
    for (unsigned int block = 0; block < BLOCKS; block++) {
        const float x = (block % BLOCKS_A_ROW) * BLOCK;
        const float y = (block / BLOCKS_A_ROW) * BLOCK;
        render_rect(color_program, x, y, x + BLOCK, y + BLOCK, 0.5f, block_color(block));
    }
    return render_end_surface();
}

// Samples the texture 1:1 into the linear output at memory in a scene. Returns the first error or 0.
static int sample_texture(const SceGxmTexture *texture, volatile unsigned int *memory) {
    SceGxmColorSurface surface;
    int result = init_surface(&surface, memory, LAYOUT_LINEAR);
    if (result < 0)
        return result;
    result = render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
    if (result < 0)
        return result;
    render_textured_rect(texture_program, texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
    return render_end_surface();
}

// Returns how many words of the surface memory hold the block color that the surface layout puts there
static unsigned int count_surface(const volatile unsigned int *memory) {
    unsigned int count = 0;
    for (unsigned int i = 0; i < PIXELS; i++)
        count += memory[i] == block_color(block_of(owner[i]));
    return count;
}

// Returns how many output pixels hold the color that the texture layout reads at their position
static unsigned int count_output(const volatile unsigned int *output, enum layout texture) {
    unsigned int count = 0;
    for (unsigned int y = 0; y < SIZE; y++)
        for (unsigned int x = 0; x < SIZE; x++)
            count += output[y * SIZE + x] == block_color(block_of(owner[index_of(texture, x, y)]));
    return count;
}

// Runs a pair on memory, where the surface comes first and the output after it. Prints each step and the counts.
static void run_pair(const struct layout_pair *pair, volatile unsigned int *memory) {
    volatile unsigned int *surface = memory;
    volatile unsigned int *output = memory + PIXELS;
    SceGxmTexture texture;
    int error = init_texture(&texture, surface, pair->texture);
    PRINTF(error, "%s: texture init", pair->name);
    if (error < 0)
        return;
    map_surface(pair->surface);
    error = draw_surface(surface, pair->surface);
    PRINTF(error, "%s: draw the surface", pair->name);
    if (error < 0)
        return;
    error = sample_texture(&texture, output);
    PRINTF(error, "%s: sample the texture", pair->name);
    if (error < 0)
        return;
    PRINTF(count_surface(surface), "%s: in memory", pair->name);
    PRINTF(count_output(output, pair->texture), "%s: right pixels", pair->name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    color_program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    if (error == 0)
        texture_program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("make the fragment programs", error);
    if (error < 0)
        test_exit();

    error = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", error);
    if (error < 0)
        test_exit();

    volatile unsigned int *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, PAIR_COUNT * PAIR_BYTES, &error);
    PRINT("allocate memory", error);
    if (memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < PAIR_COUNT; i++)
        run_pair(&pairs[i], memory + i * 2 * PIXELS);
    test_exit();
    return 0;
}
