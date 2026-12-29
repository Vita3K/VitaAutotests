// Checks the memory of a surface after a scene drew to a part of it, when the scene before drew to the same address
// with another stride or layout, or to a swizzled surface of another size.
// All surfaces are A8B8G8R8 with 4096 pixels, or 2048 for half the rows, in USER_RW_UNCACHE memory that is new for each
// case. The pixels of a swizzled surface are at the same places with a stride that is larger than its width. The first
// scene fills its surface with blocks of 8 by 8 pixels that have a color each. The second scene only draws one block of
// 16 by 16 pixels at (8, 8) of its own surface, so all other pixels keep what the first scene left in their memory.
// Some cases then draw such a block at (8, 40) of the first surface again. Each scene is waited for, and nothing reads
// the memory before the last one is done. Then the CPU counts the pixels that have the color of the last scene that
// drew to their place in memory, and how many of those are from the first scene.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define PIXELS 4096
// With the rest of the rows of a surface with twice the stride
#define CASE_PIXELS (2 * PIXELS)
#define BLOCK 8
#define PART 16
#define TILE 32
#define MAX_SCENES 3
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

typedef struct geometry {
    SceGxmColorSurfaceType type;
    int width, height, stride;
} geometry;

typedef enum {
    LINEAR_64,
    LINEAR_128,
    LINEAR_32,
    TILED_64,
    TILED_32,
    SWIZZLED_64,
    SWIZZLED_128,
    SWIZZLED_LOW,
    SWIZZLED_STRIDE,
    GEOMETRIES
} geometry_index;

static const geometry geometries[GEOMETRIES] = {
    [LINEAR_64] = { SCE_GXM_COLOR_SURFACE_LINEAR, 64, 64, 64 },
    [LINEAR_128] = { SCE_GXM_COLOR_SURFACE_LINEAR, 128, 32, 128 },
    [LINEAR_32] = { SCE_GXM_COLOR_SURFACE_LINEAR, 32, 128, 32 },
    [TILED_64] = { SCE_GXM_COLOR_SURFACE_TILED, 64, 64, 64 },
    [TILED_32] = { SCE_GXM_COLOR_SURFACE_TILED, 32, 128, 32 },
    [SWIZZLED_64] = { SCE_GXM_COLOR_SURFACE_SWIZZLED, 64, 64, 64 },
    [SWIZZLED_128] = { SCE_GXM_COLOR_SURFACE_SWIZZLED, 128, 32, 128 },
    [SWIZZLED_LOW] = { SCE_GXM_COLOR_SURFACE_SWIZZLED, 64, 32, 64 },
    [SWIZZLED_STRIDE] = { SCE_GXM_COLOR_SURFACE_SWIZZLED, 64, 64, 128 },
};

typedef struct stride_case {
    const char *name;
    int scenes;
    geometry_index surfaces[MAX_SCENES];
} stride_case;

static const stride_case cases[] = {
    { "same stride", 2, { LINEAR_64, LINEAR_64 } },
    { "twice the stride", 2, { LINEAR_64, LINEAR_128 } },
    { "half the stride", 2, { LINEAR_64, LINEAR_32 } },
    { "linear, then tiled", 2, { LINEAR_64, TILED_64 } },
    { "tiled, then linear", 2, { TILED_64, LINEAR_64 } },
    { "tiled, half the width", 2, { TILED_64, TILED_32 } },
    { "twice the stride and back", 3, { LINEAR_64, LINEAR_128, LINEAR_64 } },
    { "half the stride and back", 3, { LINEAR_64, LINEAR_32, LINEAR_64 } },
    { "tiled and back", 3, { LINEAR_64, TILED_64, LINEAR_64 } },
    { "linear, then swizzled", 2, { LINEAR_64, SWIZZLED_64 } },
    { "swizzled, then tiled", 2, { SWIZZLED_64, TILED_64 } },
    { "swizzled, twice the width", 2, { SWIZZLED_64, SWIZZLED_128 } },
    { "swizzled and back", 3, { LINEAR_64, SWIZZLED_64, LINEAR_64 } },
    { "swizzled, half the rows", 2, { SWIZZLED_64, SWIZZLED_LOW } },
    { "swizzled, twice the stride", 2, { SWIZZLED_64, SWIZZLED_STRIDE } },
};

static SceGxmRenderTarget *targets[GEOMETRIES];
static SceGxmFragmentProgram *program;
static unsigned int expected[PIXELS];

// The place in memory of pixel (x, y), in pixels
static int find_place(const geometry *surface, int x, int y) {
    if (surface->type == SCE_GXM_COLOR_SURFACE_TILED)
        return (y / TILE * (surface->width / TILE) + x / TILE) * TILE * TILE + y % TILE * TILE + x % TILE;
    if (surface->type == SCE_GXM_COLOR_SURFACE_LINEAR)
        return y * surface->stride + x;
    // The bits of y and x take turns in each square of the surface, which is never taller than wide here
    int place = x / surface->height * surface->height * surface->height;
    for (int bit = 0; 1 << bit < surface->height; bit++)
        place |= (y >> bit & 1) << (2 * bit) | (x >> bit & 1) << (2 * bit + 1);
    return place;
}

static void draw_block(const geometry *surface, int x, int y, int size, unsigned int color) {
    render_rect(program, x, y, x + size, y + size, 0.5f, color);
    for (int row = y; row < y + size; row++)
        for (int column = x; column < x + size; column++)
            expected[find_place(surface, column, row)] = color;
}

static int run_scene(geometry_index index, int scene, volatile unsigned int *memory) {
    const geometry *surface = &geometries[index];
    SceGxmColorSurface color;
    int error
        = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, surface->type, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                 SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, surface->width, surface->height, surface->stride,
                                 (void *)memory);
    if (error == 0)
        error = render_begin_surface(targets[index], NULL, &color, NULL, surface->width, surface->height);
    if (error < 0)
        return error;
    if (scene > 0) {
        draw_block(surface, 8, scene == 1 ? 8 : 40, PART, scene == 1 ? 0xFFFFFFFF : 0xFFFF00FF);
    } else {
        for (int y = 0; y < surface->height; y += BLOCK) {
            for (int x = 0; x < surface->width; x += BLOCK) {
                const unsigned int block = y / BLOCK * (surface->width / BLOCK) + x / BLOCK;
                draw_block(surface, x, y, BLOCK, 0xFF000000 | block << 16 | (255 - block * 2) << 8 | (block * 3 + 1));
            }
        }
    }
    return render_end_surface();
}

static void run_case(const stride_case *test, volatile unsigned int *memory) {
    int error = 0;
    for (int i = 0; i < test->scenes && error == 0; i++)
        error = run_scene(test->surfaces[i], i, memory);
    PRINTF(error, "%s: scenes", test->name);
    if (error < 0)
        return;
    int right = 0, first = 0;
    for (int i = 0; i < PIXELS; i++) {
        if (memory[i] != expected[i])
            continue;
        right++;
        first += expected[i] != 0xFFFFFFFF && expected[i] != 0xFFFF00FF;
    }
    PRINTF(right, "%s: right pixels", test->name);
    PRINTF(first, "%s: right pixels of the first scene", test->name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    for (int i = 0; i < GEOMETRIES && error == 0; i++)
        error = render_create_target(geometries[i].width, geometries[i].height, &targets[i]);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the program", error);
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          COUNT(cases) * CASE_PIXELS * sizeof(unsigned int), &error);
    PRINT("allocate the memory", error);
    if (program == NULL || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(cases); i++)
        run_case(&cases[i], memory + i * CASE_PIXELS);
    test_exit();
    return 0;
}
