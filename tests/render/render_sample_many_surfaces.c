// Checks that a texture samples the right surface out of many surfaces in one memory block, each cleared by a scene
// of its own, with nothing using that memory before. There are 96 linear A8B8G8R8 surfaces of 32 by 32 pixels with a
// stride of 32, one after the other in USER_RW_UNCACHE memory. Each surface is cleared to its own color, and every
// scene is waited for. Then each surface is drawn 1:1 with point filtering over an output of its own, and the test
// counts the output pixels that hold the color of their surface. After that the first 8 surfaces are cleared to new
// colors, and all 96 are sampled again into a second set of outputs. The CPU reads only the outputs, and it prints
// how many pixels of all outputs are right, and how many outputs are all right, for each set of samples.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SURFACES 96
// The first surfaces that the second pass clears again
#define REDRAWN 8
#define SIZE 32u
#define PIXELS (SIZE * SIZE)
// The passes that sample all surfaces
#define PASSES 2

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *texture_program;

// The color of surface i in pass. Each color has alpha 0xFF, and the same value in the other three bytes. The first
// REDRAWN surfaces get new colors in the second pass.
static unsigned int surface_color(unsigned int pass, unsigned int i) {
    const unsigned int id = i + 1 + (pass > 0 && i < REDRAWN ? SURFACES : 0);
    return 0xFF000000u | (id * 0x010101u);
}

// Starts a scene on the 32 by 32 surface at memory. Returns the first error or 0.
static int begin_scene(volatile unsigned int *memory) {
    SceGxmColorSurface surface;
    const int result = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                              SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                              SIZE, SIZE, SIZE, (void *)memory);
    if (result < 0)
        return result;
    return render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
}

// Clears the surface at memory to color in a scene that is waited for. Returns the first error or 0.
static int clear_surface(volatile unsigned int *memory, unsigned int color) {
    const int result = begin_scene(memory);
    if (result < 0)
        return result;
    render_clear(color);
    return render_end_surface();
}

// Clears the surfaces that pass draws, each in a scene of its own. Returns the first error or 0.
static int clear_pass(volatile unsigned int *surfaces, unsigned int pass) {
    const unsigned int count = pass > 0 ? REDRAWN : SURFACES;
    int error = 0;
    for (unsigned int i = 0; i < count && error == 0; i++)
        error = clear_surface(surfaces + i * PIXELS, surface_color(pass, i));
    return error;
}

// Draws the surface at memory 1:1 with point filtering over the output at output, in a scene that is waited for.
// Returns the first error or 0.
static int sample_surface(volatile unsigned int *memory, volatile unsigned int *output) {
    SceGxmTexture texture;
    int result = sceGxmTextureInitLinear(&texture, (const void *)memory, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8,
                                         SIZE, SIZE, 0);
    if (result == 0)
        result = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (result == 0)
        result = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (result < 0)
        return result;
    result = begin_scene(output);
    if (result < 0)
        return result;
    render_textured_rect(texture_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
    return render_end_surface();
}

// Samples all surfaces, in order, into the outputs at output. Returns the first error or 0.
static int sample_all(volatile unsigned int *surfaces, volatile unsigned int *output) {
    int error = 0;
    for (unsigned int i = 0; i < SURFACES && error == 0; i++)
        error = sample_surface(surfaces + i * PIXELS, output + i * PIXELS);
    return error;
}

// Prints how many pixels of the outputs of pass hold the color of their surface, and how many outputs are all right
static void report(const char *label, const volatile unsigned int *output, unsigned int pass) {
    unsigned int right = 0, all_right = 0;
    for (unsigned int i = 0; i < SURFACES; i++) {
        const unsigned int color = surface_color(pass, i);
        unsigned int matches = 0;
        for (unsigned int p = 0; p < PIXELS; p++)
            matches += output[i * PIXELS + p] == color;
        right += matches;
        all_right += matches == PIXELS;
    }
    PRINTF(right, "%s: right pixels", label);
    PRINTF(all_right, "%s: surfaces all right", label);
}

// Clears the surfaces of pass, samples them all into the outputs at output, and prints the result. Returns the first
// error or 0.
static int run_pass(volatile unsigned int *surfaces, volatile unsigned int *output, unsigned int pass,
                    const char *label) {
    int error = clear_pass(surfaces, pass);
    if (error == 0)
        error = sample_all(surfaces, output);
    PRINTF(error, "%s: scenes", label);
    if (error == 0)
        report(label, output, pass);
    return error;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", error);
    if (error < 0)
        test_exit();
    texture_program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the texture program", error);
    if (texture_program == NULL)
        test_exit();

    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          (1 + PASSES) * SURFACES * PIXELS * 4, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }
    error = run_pass(memory, memory + SURFACES * PIXELS, 0, "first sample");
    if (error == 0)
        run_pass(memory, memory + 2 * SURFACES * PIXELS, 1, "second sample");
    test_exit();
    return 0;
}
