// Checks what a texture samples from memory that a scene drew to, when the texture starts before the surface
// or reaches past it. Every texture is A8B8G8R8, linear, 64 pixels wide and 128 tall with a stride of 64, in
// memory from render_surface_memory(). In each case the CPU fills the texture's memory with one color, then a
// scene clears a surface inside that memory to another color. The surfaces are 64x64 at the start of the
// memory, 32x128 at the start with the same stride, and 64x64 at row 64, so the texture starts before it.
// Then a scene draws the texture 1:1 with point filtering over an output of the texture's size, and the test
// counts the output pixels inside the surface that hold the scene's color and the pixels outside it that hold
// the CPU's color.
#include <psp2/kernel/sysmem.h>
#include <stdbool.h>

#include "render.h"
#include "test.h"

#define TEXTURE_WIDTH 64u
#define TEXTURE_HEIGHT 128u
#define TEXTURE_PIXELS (TEXTURE_WIDTH * TEXTURE_HEIGHT)
#define CASES 3
// A8B8G8R8 colors, with every byte 0x00 or 0xFF and alpha 0xFF
#define SCENE_COLOR 0xFF00FF00u
#define CPU_COLOR 0xFF0000FFu

static volatile unsigned int *textures, *outputs;
static SceGxmRenderTarget *output_target;
static SceGxmFragmentProgram *texture_program;

// Returns memory for words words. Ends the test when it can't be made.
static volatile unsigned int *make_memory(unsigned int words) {
    int error = 0;
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, words * 4, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }
    return memory;
}

// Makes a color surface at memory, width by height pixels with the given stride. Returns the first error or 0.
static int init_surface(SceGxmColorSurface *surface, volatile unsigned int *memory, unsigned int width,
                        unsigned int height, unsigned int stride) {
    return sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                  SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width, height,
                                  stride, (void *)memory);
}

// Clears the surface at memory to color in a scene that is waited for. Returns the first error or 0.
static int clear_surface(SceGxmRenderTarget *target, volatile unsigned int *memory, unsigned int width,
                         unsigned int height, unsigned int color) {
    SceGxmColorSurface surface;
    int result = init_surface(&surface, memory, width, height, TEXTURE_WIDTH);
    if (result < 0)
        return result;
    result = render_begin_surface(target, NULL, &surface, NULL, width, height);
    if (result < 0)
        return result;
    render_clear(color);
    return render_end_surface();
}

// Draws the texture at texture_memory 1:1 with point filtering over output, in a scene that is waited for.
// Returns the first error or 0.
static int sample_texture(volatile unsigned int *texture_memory, volatile unsigned int *output) {
    SceGxmTexture texture;
    int result = sceGxmTextureInitLinear(&texture, (const void *)texture_memory, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8,
                                         TEXTURE_WIDTH, TEXTURE_HEIGHT, 0);
    if (result == 0)
        result = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (result == 0)
        result = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (result < 0)
        return result;
    SceGxmColorSurface surface;
    result = init_surface(&surface, output, TEXTURE_WIDTH, TEXTURE_HEIGHT, TEXTURE_WIDTH);
    if (result < 0)
        return result;
    result = render_begin_surface(output_target, NULL, &surface, NULL, TEXTURE_WIDTH, TEXTURE_HEIGHT);
    if (result < 0)
        return result;
    render_textured_rect(texture_program, &texture, 0, 0, TEXTURE_WIDTH, TEXTURE_HEIGHT, 0, 0, 1, 1);
    return render_end_surface();
}

// Counts the pixels of output that hold color, inside the width by height rectangle at (x0, y0) when inside is
// true, and outside it when inside is false
static unsigned int count_pixels(const volatile unsigned int *output, unsigned int x0, unsigned int y0,
                                 unsigned int width, unsigned int height, bool inside, unsigned int color) {
    unsigned int pixels = 0;
    for (unsigned int y = 0; y < TEXTURE_HEIGHT; y++) {
        for (unsigned int x = 0; x < TEXTURE_WIDTH; x++) {
            const bool in_area = x >= x0 && x < x0 + width && y >= y0 && y < y0 + height;
            pixels += in_area == inside && output[y * TEXTURE_WIDTH + x] == color;
        }
    }
    return pixels;
}

// Runs one case, with its memory at index. The surface is width by height pixels at (x0, y0) of the texture.
static void run_case(const char *name, unsigned int index, SceGxmRenderTarget *target, unsigned int x0,
                     unsigned int y0, unsigned int width, unsigned int height) {
    volatile unsigned int *texture_memory = textures + index * TEXTURE_PIXELS;
    volatile unsigned int *output = outputs + index * TEXTURE_PIXELS;
    for (unsigned int i = 0; i < TEXTURE_PIXELS; i++)
        texture_memory[i] = CPU_COLOR;

    int error = clear_surface(target, texture_memory + y0 * TEXTURE_WIDTH + x0, width, height, SCENE_COLOR);
    PRINTF(error, "%s: clear scene", name);
    if (error < 0)
        return;
    error = sample_texture(texture_memory, output);
    PRINTF(error, "%s: sample scene", name);
    if (error < 0)
        return;
    const unsigned int inside = count_pixels(output, x0, y0, width, height, true, SCENE_COLOR);
    const unsigned int outside = count_pixels(output, x0, y0, width, height, false, CPU_COLOR);
    PRINTF(inside, "%s: pixels of the surface with the scene color", name);
    PRINTF(outside, "%s: pixels outside it with the CPU color", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    SceGxmRenderTarget *square_target, *narrow_target;
    int error = render_create_target(TEXTURE_WIDTH, 64, &square_target);
    if (error == 0)
        error = render_create_target(32, TEXTURE_HEIGHT, &narrow_target);
    if (error == 0)
        error = render_create_target(TEXTURE_WIDTH, TEXTURE_HEIGHT, &output_target);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    texture_program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the texture program", error);
    if (error < 0)
        test_exit();

    textures = make_memory(CASES * TEXTURE_PIXELS);
    outputs = make_memory(CASES * TEXTURE_PIXELS);
    run_case("64x64 at the top", 0, square_target, 0, 0, 64, 64);
    run_case("32x128 on the left", 1, narrow_target, 0, 0, 32, 128);
    run_case("64x64 at the bottom", 2, square_target, 0, 64, 64, 64);
    test_exit();
    return 0;
}
