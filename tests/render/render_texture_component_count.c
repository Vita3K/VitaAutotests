// Checks that one fragment program samples textures of one, two and four components, in any order. The textures are
// linear, 16 by 16 pixels of one color: U8_R, U8U8_GR and U8U8U8U8_ABGR. The program is the texture program with
// another name for its sampler, so no other test has drawn with it.
// Each step draws one texture over all of a linear A8B8G8R8 surface of 16 by 16 pixels, with point filtering, in a
// scene that is waited for. The output holds the inverse of the expected color before it. The steps draw one, four,
// two, four and one components.
// The test prints the pixel at (8, 8), with only the components the texture has, and how many pixels match in them.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 16u
#define PIXELS (SIZE * SIZE)
#define MAX_PROGRAM_SIZE 1024u

typedef struct texture_case {
    const char *name;
    SceGxmTextureFormat format;
    unsigned int pixel_size;
    unsigned int color;
    // The components of the output the texture has
    unsigned int mask;
} texture_case;

static const texture_case one = { "U8_R", SCE_GXM_TEXTURE_FORMAT_U8_R, 1, 0x40, 0xFF };
static const texture_case two = { "U8U8_GR", SCE_GXM_TEXTURE_FORMAT_U8U8_GR, 2, 0x9050, 0xFFFF };
static const texture_case four
    = { "U8U8U8U8_ABGR", SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 4, 0xC0A08060, 0xFFFFFFFF };
static const texture_case *const steps[] = { &one, &four, &two, &four, &one };
#define STEP_COUNT (sizeof(steps) / sizeof(steps[0]))

static unsigned int program_copy[MAX_PROGRAM_SIZE / 4] __attribute__((aligned(16)));
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static SceGxmColorSurface surface;
static volatile unsigned int *pixels;

// Makes a program that no other test uses out of the texture program. Returns the first error or 0.
static int make_program(void) {
    const unsigned int size = sceGxmProgramGetSize(texture_f_gxp);
    if (size > MAX_PROGRAM_SIZE)
        return -1;
    sceClibMemcpy(program_copy, texture_f_gxp, size);
    const SceGxmProgram *copy = (const SceGxmProgram *)program_copy;
    char *name = (char *)sceGxmProgramParameterGetName(sceGxmProgramGetParameter(copy, 0));
    name[0] = 'c';
    int error;
    program = render_texture_program_from(copy, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    return error;
}

// Draws the texture of a step over the surface and prints what it wrote
static void run_step(unsigned int step) {
    const texture_case *texture_case = steps[step];
    unsigned char *data = render_texture_memory(PIXELS * texture_case->pixel_size);
    if (data == NULL) {
        PRINT("allocate the texture", -1);
        return;
    }
    for (unsigned int i = 0; i < PIXELS * texture_case->pixel_size; i++)
        data[i] = texture_case->color >> (i % texture_case->pixel_size * 8);
    for (unsigned int i = 0; i < PIXELS; i++)
        pixels[i] = ~texture_case->color;

    SceGxmTexture texture;
    int error = sceGxmTextureInitLinear(&texture, data, texture_case->format, SIZE, SIZE, 0);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
    if (error == 0) {
        render_textured_rect(program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
        error = render_end_surface();
    }
    PRINTF(error, "step %u, %s: draw", step, texture_case->name);
    if (error < 0)
        return;

    unsigned int matching = 0;
    for (unsigned int i = 0; i < PIXELS; i++)
        matching += (pixels[i] & texture_case->mask) == texture_case->color;
    PRINTF(pixels[8 * SIZE + 8] & texture_case->mask, "step %u, %s: pixel", step, texture_case->name);
    PRINTF(matching, "step %u, %s: pixels that match", step, texture_case->name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, PIXELS * 4, &error);
    PRINT("allocate the surface", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    const int made = make_program();
    PRINT("make the program", made);
    if (pixels == NULL || created < 0 || made < 0)
        test_exit();
    error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                   SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                   SIZE, (void *)pixels);
    PRINT("set up the surface", error);
    if (error < 0)
        test_exit();

    for (unsigned int i = 0; i < STEP_COUNT; i++)
        run_step(i);
    test_exit();
    return 0;
}
