// Checks what a texture samples from a surface after a scene drew to a part of it, when the scene before drew to a
// surface of another size at the same address.
// Every surface is A8B8G8R8 in USER_RW_UNCACHE memory that is new for each case, which the CPU fills with one color
// first. The linear and tiled ones have a stride of 64 pixels. The first scene fills its surface with blocks of 8 by 8
// pixels that have a color each. The second scene only draws one block of 16 by 16 pixels at (8, 8) of its own surface,
// so all other pixels keep what the first scene or the CPU left in their memory. Then a scene draws a texture 1:1 with
// point filtering over a linear output. In some cases the texture is drawn before the second scene too, or twice after
// it, and in one it is an arbitrary swizzled one of 32 by 40 pixels. Each scene is waited for. A scene fills the output
// with another color at the start of each case, and the CPU reads its first pixel then. At the end the test counts the
// pixels of the output that have the last color of their place in memory, the ones that a scene drew and the ones of
// the CPU.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIDE 64
#define PIXELS (SIDE * SIDE)
#define BLOCK 8
#define PART 16
#define TILE 32
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define CPU_COLOR 0xFF808080u
#define PART_COLOR 0xFFFFFFFFu
#define OUTPUT_COLOR 0xFF123456u

typedef struct size {
    int width, height;
} size;

typedef struct size_case {
    const char *name;
    SceGxmColorSurfaceType type;
    size first, second, texture;
    // How many scenes draw the texture before and after the second scene
    int before, after;
} size_case;

static const size_case cases[] = {
    { "linear, same size", SCE_GXM_COLOR_SURFACE_LINEAR, { 64, 64 }, { 64, 64 }, { 64, 64 }, 0, 1 },
    { "linear, larger", SCE_GXM_COLOR_SURFACE_LINEAR, { 32, 32 }, { 64, 64 }, { 64, 64 }, 0, 1 },
    { "linear, smaller", SCE_GXM_COLOR_SURFACE_LINEAR, { 64, 64 }, { 32, 32 }, { 64, 64 }, 0, 1 },
    { "tiled, larger", SCE_GXM_COLOR_SURFACE_TILED, { 32, 32 }, { 64, 64 }, { 64, 64 }, 0, 1 },
    { "tiled, smaller", SCE_GXM_COLOR_SURFACE_TILED, { 64, 64 }, { 32, 32 }, { 64, 64 }, 0, 1 },
    { "swizzled, larger", SCE_GXM_COLOR_SURFACE_SWIZZLED, { 32, 32 }, { 64, 64 }, { 64, 64 }, 0, 1 },
    { "swizzled, smaller", SCE_GXM_COLOR_SURFACE_SWIZZLED, { 64, 64 }, { 32, 32 }, { 64, 64 }, 0, 1 },
    { "swizzled, smaller, only its pixels", SCE_GXM_COLOR_SURFACE_SWIZZLED, { 64, 64 }, { 32, 32 }, { 32, 32 }, 0, 1 },
    { "swizzled, more rows", SCE_GXM_COLOR_SURFACE_SWIZZLED, { 32, 32 }, { 32, 64 }, { 32, 64 }, 0, 1 },
    { "swizzled, more columns", SCE_GXM_COLOR_SURFACE_SWIZZLED, { 32, 32 }, { 64, 32 }, { 64, 32 }, 0, 1 },
    { "swizzled, fewer rows", SCE_GXM_COLOR_SURFACE_SWIZZLED, { 64, 64 }, { 64, 32 }, { 64, 32 }, 0, 1 },
    { "swizzled, fewer columns", SCE_GXM_COLOR_SURFACE_SWIZZLED, { 64, 32 }, { 32, 32 }, { 64, 32 }, 0, 1 },
    { "swizzled, smaller texture", SCE_GXM_COLOR_SURFACE_SWIZZLED, { 64, 64 }, { 64, 64 }, { 32, 32 }, 0, 1 },
    { "swizzled, half as a texture", SCE_GXM_COLOR_SURFACE_SWIZZLED, { 64, 32 }, { 64, 32 }, { 32, 32 }, 0, 1 },
    { "linear, one more row", SCE_GXM_COLOR_SURFACE_LINEAR, { 64, 32 }, { 64, 32 }, { 64, 33 }, 0, 1 },
    { "linear, larger texture", SCE_GXM_COLOR_SURFACE_LINEAR, { 64, 32 }, { 64, 32 }, { 64, 64 }, 1, 1 },
    { "tiled, larger texture", SCE_GXM_COLOR_SURFACE_TILED, { 64, 32 }, { 64, 32 }, { 64, 64 }, 1, 1 },
    { "swizzled, larger texture", SCE_GXM_COLOR_SURFACE_SWIZZLED, { 32, 32 }, { 32, 32 }, { 32, 64 }, 1, 1 },
    { "swizzled, arbitrary texture", SCE_GXM_COLOR_SURFACE_SWIZZLED, { 32, 32 }, { 32, 32 }, { 32, 40 }, 1, 1 },
    { "linear, larger texture twice", SCE_GXM_COLOR_SURFACE_LINEAR, { 64, 32 }, { 64, 32 }, { 64, 64 }, 0, 2 },
    { "tiled, larger texture twice", SCE_GXM_COLOR_SURFACE_TILED, { 64, 32 }, { 64, 32 }, { 64, 64 }, 0, 2 },
    { "swizzled, larger texture twice", SCE_GXM_COLOR_SURFACE_SWIZZLED, { 32, 32 }, { 32, 32 }, { 32, 64 }, 0, 2 },
};

static SceGxmFragmentProgram *color_program, *texture_program;
static volatile unsigned int *output;
static unsigned int expected[PIXELS];

// The place in memory of pixel (x, y), in pixels
static int find_place(SceGxmColorSurfaceType type, const size *image, int x, int y) {
    if (type == SCE_GXM_COLOR_SURFACE_TILED)
        return (y / TILE * (SIDE / TILE) + x / TILE) * TILE * TILE + y % TILE * TILE + x % TILE;
    if (type == SCE_GXM_COLOR_SURFACE_LINEAR)
        return y * SIDE + x;
    // A swizzled image is a row or a column of squares, and the bits of y and x take turns in each square
    const int side = image->width < image->height ? image->width : image->height;
    int place = (x / side + y / side) * side * side;
    for (int bit = 0; 1 << bit < side; bit++)
        place |= (y >> bit & 1) << (2 * bit) | (x >> bit & 1) << (2 * bit + 1);
    return place;
}

// The render targets for scenes of 32 or 64 pixels each way
static SceGxmRenderTarget *targets[2][2];

static int begin_scene(SceGxmColorSurfaceType type, const size *image, volatile unsigned int *memory) {
    const int stride = type == SCE_GXM_COLOR_SURFACE_SWIZZLED ? image->width : SIDE;
    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, type, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                       SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, image->width, image->height, stride,
                                       (void *)memory);
    if (error == 0)
        error = render_begin_surface(targets[image->width / SIDE][image->height / SIDE], NULL, &surface, NULL,
                                     image->width, image->height);
    return error;
}

static void draw_block(SceGxmColorSurfaceType type, const size *image, int x, int y, int side, unsigned int color) {
    render_rect(color_program, x, y, x + side, y + side, 0.5f, color);
    for (int row = y; row < y + side; row++)
        for (int column = x; column < x + side; column++)
            expected[find_place(type, image, column, row)] = color;
}

static int draw_first(const size_case *test, volatile unsigned int *memory) {
    const size *image = &test->first;
    const int error = begin_scene(test->type, image, memory);
    if (error < 0)
        return error;
    for (int y = 0; y < image->height; y += BLOCK) {
        for (int x = 0; x < image->width; x += BLOCK) {
            const unsigned int block = y / BLOCK * (image->width / BLOCK) + x / BLOCK;
            draw_block(test->type, image, x, y, BLOCK, 0xFF000000 | block << 16 | (255 - block * 2) << 8 | block);
        }
    }
    return render_end_surface();
}

static int draw_second(const size_case *test, volatile unsigned int *memory) {
    const int error = begin_scene(test->type, &test->second, memory);
    if (error < 0)
        return error;
    draw_block(test->type, &test->second, BLOCK, BLOCK, PART, PART_COLOR);
    return render_end_surface();
}

static int init_texture(SceGxmTexture *texture, const size_case *test, volatile unsigned int *memory) {
    const SceGxmTextureFormat format = SCE_GXM_TEXTURE_FORMAT_A8B8G8R8;
    const int width = test->texture.width, height = test->texture.height;
    if (test->type == SCE_GXM_COLOR_SURFACE_LINEAR)
        return sceGxmTextureInitLinear(texture, (const void *)memory, format, width, height, 0);
    if (test->type == SCE_GXM_COLOR_SURFACE_TILED)
        return sceGxmTextureInitTiled(texture, (const void *)memory, format, width, height, 0);
    if (height & (height - 1))
        return sceGxmTextureInitSwizzledArbitrary(texture, (const void *)memory, format, width, height, 0);
    return sceGxmTextureInitSwizzled(texture, (const void *)memory, format, width, height, 0);
}

// Fills the output, and draws the texture of the case over it if there is one
static int draw_output(const size_case *test, volatile unsigned int *memory) {
    static const size whole = { SIDE, SIDE };
    SceGxmTexture texture;
    int error = 0;
    if (test != NULL)
        error = init_texture(&texture, test, memory);
    if (test != NULL && error == 0)
        error = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (test != NULL && error == 0)
        error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = begin_scene(SCE_GXM_COLOR_SURFACE_LINEAR, &whole, output);
    if (error < 0)
        return error;
    render_rect(color_program, 0, 0, SIDE, SIDE, 0.5f, OUTPUT_COLOR);
    if (test != NULL)
        render_textured_rect(texture_program, &texture, 0, 0, test->texture.width, test->texture.height, 0, 0, 1, 1);
    return render_end_surface();
}

static void run_case(const size_case *test, volatile unsigned int *memory) {
    for (int i = 0; i < PIXELS; i++)
        memory[i] = expected[i] = CPU_COLOR;
    int error = draw_output(NULL, NULL);
    __asm__ volatile("" : : "r"(output[0]));
    if (error == 0)
        error = draw_first(test, memory);
    for (int i = 0; i < test->before && error == 0; i++)
        error = draw_output(test, memory);
    if (error == 0)
        error = draw_second(test, memory);
    for (int i = 0; i < test->after && error == 0; i++)
        error = draw_output(test, memory);
    PRINTF(error, "%s: scenes", test->name);
    if (error < 0)
        return;
    int drawn = 0, by_cpu = 0;
    for (int y = 0; y < test->texture.height; y++) {
        for (int x = 0; x < test->texture.width; x++) {
            // Its memory has more rows than it, up to the next power of two
            const size in_memory = { test->texture.width, test->texture.height > SIDE / 2 ? SIDE : SIDE / 2 };
            const unsigned int color = expected[find_place(test->type, &in_memory, x, y)];
            if (output[y * SIDE + x] == color)
                *(color == CPU_COLOR ? &by_cpu : &drawn) += 1;
        }
    }
    PRINTF(drawn, "%s: right pixels of the scenes", test->name);
    PRINTF(by_cpu, "%s: right pixels of the CPU", test->name);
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
                                   (COUNT(cases) + 1) * PIXELS * sizeof(unsigned int), &error);
    PRINT("allocate the memory", error);
    if (color_program == NULL || texture_program == NULL || output == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(cases); i++)
        run_case(&cases[i], output + (i + 1) * PIXELS);
    test_exit();
    return 0;
}
