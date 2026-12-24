// Checks what memory holds after a surface of one format is drawn over a surface of another format at the same
// address, and what textures of both formats sample from it. Each surface is linear, 64x64 pixels with a stride
// of 64, in USER_RW_UNCACHE memory mapped for GPU reads and writes. A U5U6U5 surface takes half the memory of an
// A8B8G8R8 one, so it covers the first 32 rows of it.
// A case runs its scenes one after another and waits for each. Then it draws each texture 1:1 with point filtering
// over an A8B8G8R8 output of the same size, and waits. The test counts the output pixels that hold the
// expected colors, per part of the output. A texture of a format without alpha may give alpha 1, so the U5U6U5
// colors are compared without alpha.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define CASES 3
// Each case has its surface and two outputs, each PIXELS words
#define SLOTS 3
#define FIRST 0xFF00FF00u
#define WHITE 0xFFFFFFFFu
#define BLACK 0xFF000000u
// Two U5U6U5 pixels, the low one black and the high one white
#define MIXED 0xFFFF0000u
// What the outputs hold before a texture is drawn over them, none of the expected colors
#define NOT_DRAWN 0x5A5A5A5Au
#define ALL_BITS 0xFFFFFFFFu
#define RGB_BITS 0x00FFFFFFu

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

// Clears the surface at memory to color in a scene that is waited for. Returns the first error or 0.
static int clear_surface(volatile unsigned int *memory, SceGxmColorFormat format, unsigned int color) {
    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                       SIZE, SIZE, (void *)memory);
    if (error == 0)
        error = render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
    if (error == 0) {
        render_clear(color);
        error = render_end_surface();
    }
    return error;
}

// Draws the texture 1:1 over the A8B8G8R8 output at memory, then waits for the GPU. Returns the first error or 0.
static int sample_into(const SceGxmTexture *texture, volatile unsigned int *output) {
    for (unsigned int i = 0; i < PIXELS; i++)
        output[i] = NOT_DRAWN;
    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                       SIZE, SIZE, (void *)output);
    if (error == 0)
        error = render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
    if (error == 0) {
        render_textured_rect(program, texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
        error = render_end_surface();
    }
    return error;
}

// Makes a 64x64 linear texture of format at memory, with point filtering. Returns the first error or 0.
static int make_texture(SceGxmTexture *texture, volatile unsigned int *memory, SceGxmTextureFormat format) {
    int error = sceGxmTextureInitLinear(texture, (const void *)memory, format, SIZE, SIZE, 0);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT);
    return error;
}

// Counts the first n words that hold color in the bits of mask
static unsigned int count_color(const volatile unsigned int *words, unsigned int n, unsigned int color,
                                unsigned int mask) {
    unsigned int count = 0;
    for (unsigned int i = 0; i < n; i++)
        count += (words[i] & mask) == (color & mask);
    return count;
}

// Counts the pixels of every second column of the output from first that hold color, without alpha
static unsigned int count_columns(const volatile unsigned int *output, unsigned int first, unsigned int color) {
    unsigned int count = 0;
    for (unsigned int i = first; i < PIXELS; i += 2)
        count += (output[i] & RGB_BITS) == (color & RGB_BITS);
    return count;
}

// Clears the A8B8G8R8 surface at memory to FIRST, then the U5U6U5 surface over its first half to u5_color.
// texel is the A8B8G8R8 texel that two of those U5U6U5 pixels make.
static void run_a8_then_u5(const char *name, volatile unsigned int *memory, unsigned int u5_color, unsigned int texel) {
    volatile unsigned int *as_a8 = memory + PIXELS;
    volatile unsigned int *as_u5 = memory + 2 * PIXELS;
    SceGxmTexture a8, u5;
    int error = clear_surface(memory, SCE_GXM_COLOR_FORMAT_A8B8G8R8, FIRST);
    if (error == 0)
        error = clear_surface(memory, SCE_GXM_COLOR_FORMAT_U5U6U5_RGB, u5_color);
    if (error == 0)
        error = make_texture(&a8, memory, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
    if (error == 0)
        error = sample_into(&a8, as_a8);
    if (error == 0)
        error = make_texture(&u5, memory, SCE_GXM_TEXTURE_FORMAT_U5U6U5_RGB);
    if (error == 0)
        error = sample_into(&u5, as_u5);
    PRINTF(error, "%s: scenes", name);
    if (error != 0)
        return;
    PRINTF(count_color(as_a8, PIXELS / 2, texel, ALL_BITS), "%s: A8B8G8R8 sample, rows 0 to 31 hold the texel", name);
    PRINTF(count_color(as_a8 + PIXELS / 2, PIXELS / 2, FIRST, ALL_BITS),
           "%s: A8B8G8R8 sample, rows 32 to 63 hold the first color", name);
    PRINTF(count_color(as_u5, PIXELS, u5_color, RGB_BITS), "%s: U5U6U5 sample, pixels hold the color", name);
}

// Clears the U5U6U5 surface at memory to black, then the A8B8G8R8 surface over all of it to MIXED, and samples the
// U5U6U5 surface. Its even columns hold the low half of MIXED, black, and its odd columns the high half, white.
static void run_u5_then_a8(const char *name, volatile unsigned int *memory) {
    volatile unsigned int *as_u5 = memory + PIXELS;
    SceGxmTexture u5;
    int error = clear_surface(memory, SCE_GXM_COLOR_FORMAT_U5U6U5_RGB, BLACK);
    if (error == 0)
        error = clear_surface(memory, SCE_GXM_COLOR_FORMAT_A8B8G8R8, MIXED);
    if (error == 0)
        error = make_texture(&u5, memory, SCE_GXM_TEXTURE_FORMAT_U5U6U5_RGB);
    if (error == 0)
        error = sample_into(&u5, as_u5);
    PRINTF(error, "%s: scenes", name);
    if (error != 0)
        return;
    PRINTF(count_columns(as_u5, 0, BLACK), "%s: U5U6U5 sample, black pixels in even columns", name);
    PRINTF(count_columns(as_u5, 1, WHITE), "%s: U5U6U5 sample, white pixels in odd columns", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    if (created < 0)
        test_exit();
    int program_error = 0;
    program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &program_error);
    PRINT("create the texture program", program_error);
    if (program == NULL)
        test_exit();
    int memory_error = 0;
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          CASES * SLOTS * PIXELS * 4, &memory_error);
    PRINT("allocate memory", memory_error);
    if (memory == NULL)
        test_exit();

    const unsigned int case_words = SLOTS * PIXELS;
    run_a8_then_u5("A8B8G8R8 then U5U6U5 white", memory, WHITE, WHITE);
    run_a8_then_u5("A8B8G8R8 then U5U6U5 black", memory + case_words, BLACK, 0);
    run_u5_then_a8("U5U6U5 then A8B8G8R8", memory + 2 * case_words);
    test_exit();
    return 0;
}
