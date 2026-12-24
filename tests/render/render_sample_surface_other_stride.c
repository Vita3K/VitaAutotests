// Checks how two surfaces in one block, with different strides, read and write each other's pixels. A 64x64
// surface with a stride of 64 pixels is cleared to red, then a 64x32 surface with a stride of 128 pixels, at the
// same address, is cleared to blue. Its rows land on every second row of the first, so the rows between them stay
// red. Each layout is sampled 1:1 with point filtering into an output surface of the texture's size, and the CPU
// counts the output pixels of each color after the last scene. Then the first surface is cleared to green, and
// the 64x32 layout is sampled again.
// Every scene is waited for before the next one starts, and the CPU reads the outputs only at the end.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define FULL_ROWS 64u
#define HALF_ROWS 32u
#define FULL_STRIDE 64u
#define HALF_STRIDE 128u
// The two surfaces share their first words, 4 bytes each
#define FULL_WORDS (FULL_STRIDE * FULL_ROWS)
#define HALF_WORDS (SIZE * HALF_ROWS)
// The output surfaces follow them in the block
#define FULL_OUT FULL_WORDS
#define HALF_OUT (FULL_OUT + SIZE * FULL_ROWS)
#define HALF_OUT_AGAIN (HALF_OUT + HALF_WORDS)
#define BLOCK_WORDS (HALF_OUT_AGAIN + HALF_WORDS)

#define COLOR_RED 0xFF0000FFu
#define COLOR_BLUE 0xFFFF0000u
#define COLOR_GREEN 0xFF00FF00u

static SceGxmRenderTarget *full_target, *half_target;

// Sets up a linear A8B8G8R8 surface of SIZE pixels wide and height rows, with stride pixels in a row, at memory
static int init_surface(SceGxmColorSurface *surface, volatile unsigned int *memory, unsigned int height,
                        unsigned int stride) {
    return sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                  SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, height,
                                  stride, (void *)memory);
}

// Clears the surface at memory to color in a scene. Returns the first error or 0.
static int clear_surface(SceGxmRenderTarget *target, volatile unsigned int *memory, unsigned int height,
                         unsigned int stride, unsigned int color) {
    SceGxmColorSurface surface;
    int result = init_surface(&surface, memory, height, stride);
    if (result < 0)
        return result;
    result = render_begin_surface(target, NULL, &surface, NULL, SIZE, height);
    if (result < 0)
        return result;
    render_clear(color);
    return render_end_surface();
}

// Draws texture 1:1 over the output surface at memory in a scene. Returns the first error or 0.
static int sample_surface(SceGxmRenderTarget *target, SceGxmFragmentProgram *program, const SceGxmTexture *texture,
                          volatile unsigned int *memory, unsigned int height) {
    SceGxmColorSurface surface;
    int result = init_surface(&surface, memory, height, SIZE);
    if (result < 0)
        return result;
    result = render_begin_surface(target, NULL, &surface, NULL, SIZE, height);
    if (result < 0)
        return result;
    render_textured_rect(program, texture, 0, 0, SIZE, height, 0, 0, 1, 1);
    return render_end_surface();
}

// Returns how many of the words from memory hold color
static unsigned int count_color(const volatile unsigned int *memory, unsigned int words, unsigned int color) {
    unsigned int count = 0;
    for (unsigned int i = 0; i < words; i++)
        count += memory[i] == color;
    return count;
}

// Returns how many pixels of every second row of the full output from first hold color
static unsigned int count_rows(const volatile unsigned int *output, unsigned int first, unsigned int color) {
    unsigned int count = 0;
    for (unsigned int row = first; row < FULL_ROWS; row += 2)
        count += count_color(output + row * SIZE, SIZE, color);
    return count;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = render_create_target(SIZE, FULL_ROWS, &full_target);
    if (error == 0)
        error = render_create_target(SIZE, HALF_ROWS, &half_target);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();

    volatile unsigned int *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_WORDS * 4, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }
    SceGxmFragmentProgram *program
        = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the texture program", error);
    if (error < 0)
        test_exit();

    SceGxmTexture full_texture, half_texture;
    error = sceGxmTextureInitLinear(&full_texture, (const void *)memory, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, SIZE,
                                    FULL_ROWS, 0);
    if (error == 0)
        error = sceGxmTextureInitLinearStrided(&half_texture, (const void *)memory, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8,
                                               SIZE, HALF_ROWS, HALF_STRIDE * 4);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(&full_texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&full_texture, SCE_GXM_TEXTURE_FILTER_POINT);
    // A strided texture has no filter of its own for minification
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&half_texture, SCE_GXM_TEXTURE_FILTER_POINT);
    PRINT("set up the textures", error);
    if (error < 0)
        test_exit();

    // The first surface is cleared to red, then the second one, at the same address, to blue
    error = clear_surface(full_target, memory, FULL_ROWS, FULL_STRIDE, COLOR_RED);
    if (error == 0)
        error = clear_surface(half_target, memory, HALF_ROWS, HALF_STRIDE, COLOR_BLUE);
    PRINT("clear the surfaces", error);
    if (error < 0)
        test_exit();

    // Both layouts are sampled, then the first surface is cleared to green and the 64x32 layout sampled again
    error = sample_surface(full_target, program, &full_texture, memory + FULL_OUT, FULL_ROWS);
    if (error == 0)
        error = sample_surface(half_target, program, &half_texture, memory + HALF_OUT, HALF_ROWS);
    if (error == 0)
        error = clear_surface(full_target, memory, FULL_ROWS, FULL_STRIDE, COLOR_GREEN);
    if (error == 0)
        error = sample_surface(half_target, program, &half_texture, memory + HALF_OUT_AGAIN, HALF_ROWS);
    PRINT("sample, clear and sample again", error);
    if (error < 0)
        test_exit();

    PRINT("sampled full layout: blue pixels in even rows", count_rows(memory + FULL_OUT, 0, COLOR_BLUE));
    PRINT("sampled full layout: red pixels in odd rows", count_rows(memory + FULL_OUT, 1, COLOR_RED));
    PRINT("sampled strided layout: blue pixels", count_color(memory + HALF_OUT, HALF_WORDS, COLOR_BLUE));
    PRINT("sampled strided layout, after the clear: green pixels",
          count_color(memory + HALF_OUT_AGAIN, HALF_WORDS, COLOR_GREEN));
    test_exit();
    return 0;
}
