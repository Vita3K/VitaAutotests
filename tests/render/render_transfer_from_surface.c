// Checks transfers that read from a surface a scene drew to, or write to one, when only the GPU used the memory before.
// All surfaces are 64 by 64 pixels of 4 bytes with a stride of 64, in USER_RW_UNCACHE memory that is new for each case.
// A scene fills the source with blocks of 8 by 8 pixels that have a value each: colors in an A8B8G8R8 surface, or
// depths in a DF32 surface with force store on. Then transfers with 4 byte pixels copy from it to linear memory, called
// the result. Scenes and transfers are waited for one by one. Then a scene draws the result as an A8B8G8R8 texture 1:1
// with point filtering, except for depths, and only then the CPU reads anything. It counts the pixels of the drawing
// and of the result that have the value that was last written to their place.
// The CPU fills the result with a value before the first scene, except where it is the source or a scene draws it.
// The cases:
// - "part": copies 32 by 32 pixels from (16, 16) to (8, 24)
// - "tiled surface": copies all pixels of a tiled surface
// - "downscale": halves the size of all pixels, so each block gives 4 by 4 pixels of its color
// - "two copies": copies all pixels to other memory, and from there to the result
// - "inside the surface": copies the left half of the surface to its right half, the result is the surface
// - "inside, then a scene": the same, then a scene draws 16 by 16 pixels at (8, 8) of the surface
// - "over a surface": a scene draws all of the result in one color first, then the left half is copied to it
// - "over a surface, then a scene": the same, then a scene draws 16 by 16 pixels at (8, 8) of the result
// - "depth": copies all depths
// - "part of depth": copies 32 by 32 depths from (16, 16) to (8, 24)
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define PIXELS (SIZE * SIZE)
#define BLOCK 8
#define STRIDE_BYTES (SIZE * 4)
#define FORMAT SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR
#define CPU_VALUE 0xFF111111u
#define OLD_COLOR 0xFF0000FFu
#define NEW_COLOR 0xFFFFFFFFu
// The source, the result, other memory for a copy or a color surface, and the drawing
#define CASE_SURFACES 4
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

typedef enum { COPY, COPY_TWICE, DOWNSCALE } transfer_kind;

static const struct {
    const char *name;
    transfer_kind kind;
    int depth, tiled;
    // The result is the source, or a scene draws over it first
    int inside, over_surface;
    int from_x, from_y, width, height, to_x, to_y;
    int scene_after;
} cases[] = {
    { "part", COPY, 0, 0, 0, 0, 16, 16, 32, 32, 8, 24, 0 },
    { "tiled surface", COPY, 0, 1, 0, 0, 0, 0, 64, 64, 0, 0, 0 },
    { "downscale", DOWNSCALE, 0, 0, 0, 0, 0, 0, 64, 64, 0, 0, 0 },
    { "two copies", COPY_TWICE, 0, 0, 0, 0, 0, 0, 64, 64, 0, 0, 0 },
    { "inside the surface", COPY, 0, 0, 1, 0, 0, 0, 32, 64, 32, 0, 0 },
    { "inside, then a scene", COPY, 0, 0, 1, 0, 0, 0, 32, 64, 32, 0, 1 },
    { "over a surface", COPY, 0, 0, 0, 1, 0, 0, 32, 64, 0, 0, 0 },
    { "over a surface, then a scene", COPY, 0, 0, 0, 1, 0, 0, 32, 64, 0, 0, 1 },
    { "depth", COPY, 1, 0, 0, 0, 0, 0, 64, 64, 0, 0, 0 },
    { "part of depth", COPY, 1, 0, 0, 0, 16, 16, 32, 32, 8, 24, 0 },
};

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_program, *texture_program;
// The color of each pixel of the result, or the number of its block plus one for depths
static unsigned int expected[PIXELS];

static unsigned int find_block(int x, int y) {
    return y / BLOCK * (SIZE / BLOCK) + x / BLOCK;
}

static unsigned int block_color(unsigned int block) {
    return 0xFF000000 | block << 16 | (255 - block * 2) << 8 | (block * 3 + 1);
}

static float block_depth(unsigned int block) {
    return (block + 1) / 128.0f;
}

static int begin_scene(volatile unsigned int *pixels, int tiled, const SceGxmDepthStencilSurface *depth) {
    SceGxmColorSurface surface;
    const int error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                                             tiled ? SCE_GXM_COLOR_SURFACE_TILED : SCE_GXM_COLOR_SURFACE_LINEAR,
                                             SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                             SIZE, SIZE, (void *)pixels);
    return error < 0 ? error : render_begin_surface(target, NULL, &surface, depth, SIZE, SIZE);
}

static int color_scene(volatile unsigned int *pixels, int first, int end, unsigned int color) {
    const int error = begin_scene(pixels, 0, NULL);
    if (error < 0)
        return error;
    render_rect(color_program, first, first, end, end, 0.5f, color);
    return render_end_surface();
}

static int source_scene(int index, volatile unsigned int *source, volatile unsigned int *other) {
    SceGxmDepthStencilSurface depth;
    int error = 0;
    if (cases[index].depth) {
        error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, (void *)source, NULL);
        if (error < 0)
            return error;
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
        error = begin_scene(other, 0, &depth);
    } else {
        error = begin_scene(source, cases[index].tiled, NULL);
    }
    if (error < 0)
        return error;
    if (cases[index].depth) {
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    }
    for (int y = 0; y < SIZE; y += BLOCK) {
        for (int x = 0; x < SIZE; x += BLOCK) {
            const unsigned int block = find_block(x, y);
            render_rect(color_program, x, y, x + BLOCK, y + BLOCK, block_depth(block), block_color(block));
        }
    }
    return render_end_surface();
}

static int copy(int width, int height, SceGxmTransferType type, volatile unsigned int *from, int from_x, int from_y,
                volatile unsigned int *to, int to_x, int to_y) {
    const int error = sceGxmTransferCopy(width, height, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE, FORMAT, type,
                                         (const void *)from, from_x, from_y, STRIDE_BYTES, FORMAT,
                                         SCE_GXM_TRANSFER_LINEAR, (void *)to, to_x, to_y, STRIDE_BYTES, NULL, 0, NULL);
    return error < 0 ? error : sceGxmTransferFinish();
}

static int run_transfers(int index, volatile unsigned int *source, volatile unsigned int *other,
                         volatile unsigned int *result) {
    const int from_x = cases[index].from_x, from_y = cases[index].from_y;
    const int width = cases[index].width, height = cases[index].height;
    if (cases[index].kind == DOWNSCALE) {
        const int error = sceGxmTransferDownscale(FORMAT, (const void *)source, from_x, from_y, width, height,
                                                  STRIDE_BYTES, FORMAT, (void *)result, cases[index].to_x,
                                                  cases[index].to_y, STRIDE_BYTES, NULL, 0, NULL);
        return error < 0 ? error : sceGxmTransferFinish();
    }
    if (cases[index].kind == COPY_TWICE) {
        const int error = copy(SIZE, SIZE, SCE_GXM_TRANSFER_LINEAR, source, 0, 0, other, 0, 0);
        if (error < 0)
            return error;
        source = other;
    }
    return copy(width, height, cases[index].tiled ? SCE_GXM_TRANSFER_TILED : SCE_GXM_TRANSFER_LINEAR, source, from_x,
                from_y, result, cases[index].to_x, cases[index].to_y);
}

static int sample_scene(volatile unsigned int *result, volatile unsigned int *drawing) {
    SceGxmTexture texture;
    int error = sceGxmTextureInitLinear(&texture, (const void *)result, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, SIZE, SIZE, 0);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = begin_scene(drawing, 0, NULL);
    if (error < 0)
        return error;
    render_textured_rect(texture_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
    return render_end_surface();
}

static void find_expected(int index) {
    const int scale = cases[index].kind == DOWNSCALE ? 2 : 1;
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            unsigned int *pixel = &expected[y * SIZE + x];
            const int from_x = (x - cases[index].to_x) * scale, from_y = (y - cases[index].to_y) * scale;
            if (cases[index].scene_after && x >= 8 && x < 24 && y >= 8 && y < 24) {
                *pixel = NEW_COLOR;
            } else if (from_x >= 0 && from_x < cases[index].width && from_y >= 0 && from_y < cases[index].height) {
                const unsigned int block = find_block(cases[index].from_x + from_x, cases[index].from_y + from_y);
                *pixel = cases[index].depth ? block + 1 : block_color(block);
            } else if (cases[index].inside) {
                *pixel = block_color(find_block(x, y));
            } else if (cases[index].over_surface) {
                *pixel = OLD_COLOR;
            } else {
                *pixel = cases[index].depth ? 0 : CPU_VALUE;
            }
        }
    }
}

static int is_right(int index, const volatile unsigned int *result, int i) {
    if (!cases[index].depth)
        return result[i] == expected[i];
    if (expected[i] == 0)
        return result[i] == CPU_VALUE;
    const float difference = ((const volatile float *)result)[i] - block_depth(expected[i] - 1);
    return difference > -1.0f / 1024.0f && difference < 1.0f / 1024.0f;
}

static void run_case(int index, volatile unsigned int *memory) {
    const char *name = cases[index].name;
    volatile unsigned int *source = memory, *other = memory + 2 * PIXELS, *drawing = memory + 3 * PIXELS;
    volatile unsigned int *result = cases[index].inside ? source : memory + PIXELS;
    if (!cases[index].inside && !cases[index].over_surface) {
        for (int i = 0; i < PIXELS; i++)
            result[i] = CPU_VALUE;
    }
    int error = cases[index].over_surface ? color_scene(result, 0, SIZE, OLD_COLOR) : 0;
    if (error == 0)
        error = source_scene(index, source, other);
    if (error == 0)
        error = run_transfers(index, source, other, result);
    if (error == 0 && cases[index].scene_after)
        error = color_scene(result, 8, 24, NEW_COLOR);
    if (error == 0 && !cases[index].depth)
        error = sample_scene(result, drawing);
    PRINTF(error, "%s: scenes and transfers", name);
    if (error < 0)
        return;

    find_expected(index);
    int drawn = 0, stored = 0;
    for (int i = 0; i < PIXELS; i++) {
        drawn += !cases[index].depth && drawing[i] == expected[i];
        stored += is_right(index, result, i);
    }
    if (!cases[index].depth)
        PRINTF(drawn, "%s: right pixels in the drawing", name);
    PRINTF(stored, "%s: right pixels in memory", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          COUNT(cases) * CASE_SURFACES * PIXELS * 4, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    color_program = render_color_program(NULL);
    texture_program = render_texture_program(NULL);
    PRINT("create the programs", color_program == NULL || texture_program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || color_program == NULL || texture_program == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(cases); i++)
        run_case(i, memory + i * CASE_SURFACES * PIXELS);
    test_exit();
    return 0;
}
