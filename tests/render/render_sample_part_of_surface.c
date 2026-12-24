// Checks what textures sample when they start in the middle of a surface of the same layout, and nothing read that
// surface before. Each case has its own 128 by 128 A8B8G8R8 surface in USER_RW_UNCACHE memory. A scene draws it as
// 64 blocks of 16 by 16 pixels, each block in its own color. Then textures that start inside its memory are drawn
// 1:1 with point filtering, each over an output of its own size, in a scene that is waited for. The cases are a
// linear 32 by 32 texture at pixel (48, 80), two tiled textures, the third row of tiles and the tile at (64, 32),
// and four swizzled 64 by 64 textures, the quarters of the surface in Morton order. The test counts the output
// pixels that hold the color the surface has there.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SURFACE 128u
#define SURFACE_PIXELS (SURFACE * SURFACE)
#define SURFACE_BYTES (SURFACE_PIXELS * 4)
#define BLOCK 16u
#define BLOCKS_PER_ROW (SURFACE / BLOCK)
#define TILE 32u
#define TILE_PIXELS (TILE * TILE)
#define TILES_PER_ROW (SURFACE / TILE)
#define QUARTER_PIXELS (64u * 64u)
#define CASES 3u
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

enum layout { LAYOUT_LINEAR, LAYOUT_TILED, LAYOUT_SWIZZLED };

struct texture_case {
    const char *name;
    enum layout layout;
    // Where the texture starts, in pixels from the start of the surface memory, and which pixel of the surface that is
    unsigned int first;
    unsigned int x, y;
    unsigned int width, height;
};

static const struct texture_case linear_textures[] = {
    { "linear 32x32 at (48, 80)", LAYOUT_LINEAR, 80 * SURFACE + 48, 48, 80, 32, 32 },
};
static const struct texture_case tiled_textures[] = {
    { "tiled 128x32 at (0, 64)", LAYOUT_TILED, 2 * TILES_PER_ROW * TILE_PIXELS, 0, 64, 128, 32 },
    { "tiled 32x32 at (64, 32)", LAYOUT_TILED, (1 * TILES_PER_ROW + 2) * TILE_PIXELS, 64, 32, 32, 32 },
};
static const struct texture_case swizzled_textures[] = {
    { "swizzled 64x64 at (0, 0)", LAYOUT_SWIZZLED, 0 * QUARTER_PIXELS, 0, 0, 64, 64 },
    { "swizzled 64x64 at (0, 64)", LAYOUT_SWIZZLED, 1 * QUARTER_PIXELS, 0, 64, 64, 64 },
    { "swizzled 64x64 at (64, 0)", LAYOUT_SWIZZLED, 2 * QUARTER_PIXELS, 64, 0, 64, 64 },
    { "swizzled 64x64 at (64, 64)", LAYOUT_SWIZZLED, 3 * QUARTER_PIXELS, 64, 64, 64, 64 },
};

static SceGxmRenderTarget *surface_target;
static SceGxmFragmentProgram *color_program, *texture_program;

// The color of the block that holds pixel (x, y) of the surface
static unsigned int pixel_color(unsigned int x, unsigned int y) {
    return 0xFF000000u | (y / BLOCK * BLOCKS_PER_ROW + x / BLOCK + 1);
}

// Draws the surface of type at memory as blocks, in a scene that is waited for. Returns 0, or the first error.
static int draw_blocks(volatile unsigned int *surface, SceGxmColorSurfaceType type) {
    SceGxmColorSurface color;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, type,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SURFACE,
                                       SURFACE, SURFACE, (void *)surface);
    if (error == 0)
        error = render_begin_surface(surface_target, NULL, &color, NULL, SURFACE, SURFACE);
    if (error < 0)
        return error;
    for (unsigned int y = 0; y < SURFACE; y += BLOCK)
        for (unsigned int x = 0; x < SURFACE; x += BLOCK)
            render_rect(color_program, x, y, x + BLOCK, y + BLOCK, 0.5f, pixel_color(x, y));
    return render_end_surface();
}

// Samples tc 1:1 into output, an A8B8G8R8 surface of the texture's size, in a scene that is waited for. Prints
// which step failed. Returns 0, or the first error.
static int sample_texture(volatile unsigned int *surface, volatile unsigned int *output,
                          const struct texture_case *tc) {
    const void *data = (const void *)(surface + tc->first);
    SceGxmTexture texture;
    int error;
    switch (tc->layout) {
    case LAYOUT_LINEAR:
        error = sceGxmTextureInitLinearStrided(&texture, data, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, tc->width, tc->height,
                                               SURFACE * 4);
        break;
    case LAYOUT_TILED:
        error = sceGxmTextureInitTiled(&texture, data, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, tc->width, tc->height, 0);
        break;
    default:
        error = sceGxmTextureInitSwizzled(&texture, data, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, tc->width, tc->height, 0);
        break;
    }
    // A strided texture has no filter of its own for minification
    if (error == 0 && tc->layout != LAYOUT_LINEAR)
        error = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    PRINTF(error, "%s: texture", tc->name);
    if (error < 0)
        return error;

    // Zero pixels match none of the expected colors, since those have alpha 0xFF
    for (unsigned int i = 0; i < tc->width * tc->height; i++)
        output[i] = 0;
    SceGxmColorSurface color;
    error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                   SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, tc->width,
                                   tc->height, tc->width, (void *)output);
    SceGxmRenderTarget *target = NULL;
    if (error == 0)
        error = render_create_target(tc->width, tc->height, &target);
    PRINTF(error, "%s: output and target", tc->name);
    if (error < 0)
        return error;

    error = render_begin_surface(target, NULL, &color, NULL, tc->width, tc->height);
    if (error == 0) {
        render_textured_rect(texture_program, &texture, 0, 0, tc->width, tc->height, 0, 0, 1, 1);
        error = render_end_surface();
    }
    const int destroyed = sceGxmDestroyRenderTarget(target);
    if (error == 0)
        error = destroyed;
    PRINTF(error, "%s: scene", tc->name);
    return error;
}

// Counts the output pixels that hold the color the surface has where the texture is
static unsigned int count_right(const volatile unsigned int *output, const struct texture_case *tc) {
    unsigned int right = 0;
    for (unsigned int y = 0; y < tc->height; y++)
        for (unsigned int x = 0; x < tc->width; x++)
            right += output[y * tc->width + x] == pixel_color(tc->x + x, tc->y + y);
    return right;
}

// Draws the surface of type at memory, then samples each of its textures and counts the right pixels. A step that
// fails ends the case.
static void run_case(const char *name, SceGxmColorSurfaceType type, volatile unsigned int *surface,
                     volatile unsigned int *output, const struct texture_case *textures, unsigned int count) {
    int error = draw_blocks(surface, type);
    PRINTF(error, "%s: draw the blocks", name);
    if (error < 0)
        return;
    for (unsigned int t = 0; t < count; t++) {
        error = sample_texture(surface, output, &textures[t]);
        if (error < 0)
            return;
        PRINTF(count_right(output, &textures[t]), "%s: right pixels", textures[t].name);
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(SURFACE, SURFACE, &surface_target);
    PRINT("create the render target", error);
    if (error < 0)
        test_exit();
    color_program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("make the color program", error);
    texture_program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("make the texture program", error);
    if (color_program == NULL || texture_program == NULL)
        test_exit();

    volatile unsigned int *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, CASES * SURFACE_BYTES, &error);
    PRINT("allocate the surface memory", error);
    volatile unsigned int *output
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SURFACE_BYTES, &error);
    PRINT("allocate the output memory", error);
    if (memory == NULL || output == NULL)
        test_exit();

    run_case("linear", SCE_GXM_COLOR_SURFACE_LINEAR, memory, output, linear_textures, COUNT(linear_textures));
    run_case("tiled", SCE_GXM_COLOR_SURFACE_TILED, memory + SURFACE_PIXELS, output, tiled_textures,
             COUNT(tiled_textures));
    run_case("swizzled", SCE_GXM_COLOR_SURFACE_SWIZZLED, memory + 2 * SURFACE_PIXELS, output, swizzled_textures,
             COUNT(swizzled_textures));
    test_exit();
    return 0;
}
