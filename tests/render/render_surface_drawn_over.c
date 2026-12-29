// Checks what a surface has after a scene on another surface drew to a part of its memory, and then a scene of its own
// drew to another part.
// Every surface is A8B8G8R8 in USER_RW_UNCACHE memory that is new for each case, which the CPU fills with one color
// first. A scene fills the first surface with one color. The next one fills another surface with a second color, which
// takes one half of the memory of the first one and as much memory next to it. The last scene draws one block of 16 by
// 16 pixels at (8, 8) of the first surface, or of a smaller one at the same address. Every scene is waited for. Then a
// scene draws a texture of the last surface 1:1 with point filtering over a linear output, or the CPU reads the memory
// of the last surface.
// The test counts the pixels that have the last color of their place in memory: the ones of the first scene, of the
// second one and of the last one.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIDE 64
#define PIXELS (SIDE * SIDE)
// The memory of a case, for two surfaces of 64 by 64 pixels
#define CASE_PIXELS (PIXELS * 2)
#define TILE 32
#define BLOCK 16
#define BLOCK_START 8
#define SCENES 3
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define CPU_COLOR 0xFF808080u
#define OUTPUT_COLOR 0xFF123456u

typedef struct image {
    // The first pixel in the memory of the case
    int start;
    int width, height;
} image;

typedef struct over_case {
    const char *name;
    SceGxmColorSurfaceType type;
    image scenes[SCENES];
} over_case;

static const over_case cases[] = {
    { "linear, first half", SCE_GXM_COLOR_SURFACE_LINEAR, { { 2048, 64, 64 }, { 0, 64, 64 }, { 2048, 64, 64 } } },
    { "linear, second half", SCE_GXM_COLOR_SURFACE_LINEAR, { { 0, 64, 64 }, { 2048, 64, 64 }, { 0, 64, 64 } } },
    { "tiled, first half", SCE_GXM_COLOR_SURFACE_TILED, { { 2048, 64, 64 }, { 0, 64, 64 }, { 2048, 64, 64 } } },
    { "tiled, second half", SCE_GXM_COLOR_SURFACE_TILED, { { 0, 64, 64 }, { 2048, 64, 64 }, { 0, 64, 64 } } },
    { "swizzled, first half", SCE_GXM_COLOR_SURFACE_SWIZZLED, { { 1024, 32, 64 }, { 0, 32, 64 }, { 1024, 32, 64 } } },
    { "swizzled, second half", SCE_GXM_COLOR_SURFACE_SWIZZLED, { { 0, 32, 64 }, { 1024, 32, 64 }, { 0, 32, 64 } } },
    { "swizzled, smaller", SCE_GXM_COLOR_SURFACE_SWIZZLED, { { 1024, 32, 64 }, { 0, 32, 64 }, { 1024, 32, 32 } } },
};

static const unsigned int colors[SCENES] = { 0xFF2040C0u, 0xFF40C020u, 0xFFFFFFFFu };
static SceGxmFragmentProgram *color_program, *texture_program;
static volatile unsigned int *output;
static unsigned int expected[CASE_PIXELS];
// The render targets for scenes of 32 or 64 pixels each way
static SceGxmRenderTarget *targets[2][2];

// The place in memory of pixel (x, y)
static int find_place(SceGxmColorSurfaceType type, const image *image, int x, int y) {
    if (type == SCE_GXM_COLOR_SURFACE_TILED)
        return image->start + (y / TILE * (SIDE / TILE) + x / TILE) * TILE * TILE + y % TILE * TILE + x % TILE;
    if (type == SCE_GXM_COLOR_SURFACE_LINEAR)
        return image->start + y * SIDE + x;
    // A swizzled image is a column of squares, and the bits of y and x take turns in each square
    const int side = image->width;
    int place = image->start + y / side * side * side;
    for (int bit = 0; 1 << bit < side; bit++)
        place |= (y >> bit & 1) << (2 * bit) | (x >> bit & 1) << (2 * bit + 1);
    return place;
}

static int begin_scene(SceGxmColorSurfaceType type, const image *image, volatile unsigned int *memory) {
    const int stride = type == SCE_GXM_COLOR_SURFACE_SWIZZLED ? image->width : SIDE;
    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, type, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                       SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, image->width, image->height, stride,
                                       (void *)(memory + image->start));
    if (error == 0)
        error = render_begin_surface(targets[image->width / SIDE][image->height / SIDE], NULL, &surface, NULL,
                                     image->width, image->height);
    return error;
}

static int draw_scene(const over_case *test, int scene, volatile unsigned int *memory) {
    const image *image = &test->scenes[scene];
    const int is_last = scene == SCENES - 1;
    const int x0 = is_last ? BLOCK_START : 0, x1 = is_last ? BLOCK_START + BLOCK : image->width;
    const int y0 = is_last ? BLOCK_START : 0, y1 = is_last ? BLOCK_START + BLOCK : image->height;
    const int error = begin_scene(test->type, image, memory);
    if (error < 0)
        return error;
    render_rect(color_program, x0, y0, x1, y1, 0.5f, colors[scene]);
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            expected[find_place(test->type, image, x, y)] = colors[scene];
    return render_end_surface();
}

static int draw_texture(SceGxmColorSurfaceType type, const image *image, volatile unsigned int *memory) {
    static const struct image whole = { 0, SIDE, SIDE };
    const SceGxmTextureFormat format = SCE_GXM_TEXTURE_FORMAT_A8B8G8R8;
    const void *data = (const void *)(memory + image->start);
    SceGxmTexture texture;
    int error;
    if (type == SCE_GXM_COLOR_SURFACE_LINEAR)
        error = sceGxmTextureInitLinear(&texture, data, format, image->width, image->height, 0);
    else if (type == SCE_GXM_COLOR_SURFACE_TILED)
        error = sceGxmTextureInitTiled(&texture, data, format, image->width, image->height, 0);
    else
        error = sceGxmTextureInitSwizzled(&texture, data, format, image->width, image->height, 0);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = begin_scene(SCE_GXM_COLOR_SURFACE_LINEAR, &whole, output);
    if (error < 0)
        return error;
    render_rect(color_program, 0, 0, SIDE, SIDE, 0.5f, OUTPUT_COLOR);
    render_textured_rect(texture_program, &texture, 0, 0, image->width, image->height, 0, 0, 1, 1);
    return render_end_surface();
}

static void run_case(const over_case *test, int by_cpu, volatile unsigned int *memory) {
    for (int i = 0; i < CASE_PIXELS; i++)
        memory[i] = expected[i] = CPU_COLOR;
    const image *last = &test->scenes[SCENES - 1];
    const char *reader = by_cpu ? "read by the CPU" : "as a texture";
    int error = 0;
    for (int i = 0; i < SCENES && error == 0; i++)
        error = draw_scene(test, i, memory);
    if (error == 0 && !by_cpu)
        error = draw_texture(test->type, last, memory);
    PRINTF(error, "%s, %s: scenes", test->name, reader);
    if (error < 0)
        return;
    int right[SCENES] = { 0 };
    for (int y = 0; y < last->height; y++) {
        for (int x = 0; x < last->width; x++) {
            const int place = find_place(test->type, last, x, y);
            const unsigned int color = by_cpu ? memory[place] : output[y * SIDE + x];
            for (int i = 0; i < SCENES; i++)
                right[i] += color == expected[place] && color == colors[i];
        }
    }
    PRINTF(right[0], "%s, %s: right pixels of the first scene", test->name, reader);
    PRINTF(right[1], "%s, %s: right pixels of the other surface", test->name, reader);
    PRINTF(right[2], "%s, %s: right pixels of the last scene", test->name, reader);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    for (int i = 0; i < 4 && error == 0; i++)
        error = render_create_target(i & 1 ? SIDE : SIDE / 2, i & 2 ? SIDE : SIDE / 2, &targets[i & 1][i >> 1]);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    color_program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    if (color_program != NULL)
        texture_program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the programs", error);
    output = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                   (PIXELS + 2 * COUNT(cases) * CASE_PIXELS) * sizeof(unsigned int), &error);
    PRINT("allocate the memory", error);
    if (color_program == NULL || texture_program == NULL || output == NULL)
        test_exit();

    for (unsigned int i = 0; i < 2 * COUNT(cases); i++)
        run_case(&cases[i / 2], i & 1, output + PIXELS + i * CASE_PIXELS);
    test_exit();
    return 0;
}
