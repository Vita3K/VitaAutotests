// Checks that a scene keeps what the CPU wrote to its color surface, when the CPU never read what the scene before drew
// there.
//
// The surface is a linear A8B8G8R8 surface of 64 by 64 pixels in USER_RW_UNCACHE memory, with new memory for each case.
// A first scene draws green over the whole surface. After the GPU is done, the CPU writes red to all the pixels, or to
// the ones of the top half. It only writes. A second scene then draws a blue rectangle from (16, 16) to (48, 48).
// The test prints how many pixels are red, green and blue at the end.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define PIXELS (SIZE * SIZE)
#define SURFACE_BYTES (PIXELS * 4)
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u

static const struct {
    const char *name;
    int rows;
} cases[] = {
    { "all", SIZE },
    { "top half", SIZE / 2 },
};
#define CASE_COUNT (int)(sizeof(cases) / sizeof(cases[0]))

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

// Draws a square in one color and waits for the GPU. Returns the first error or 0.
static int draw_square(volatile unsigned int *pixels, int start, int end, unsigned int color) {
    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                       SIZE, (void *)pixels);
    if (error == 0)
        error = render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
    if (error < 0)
        return error;
    render_rect(program, start, start, end, end, 0.5f, color);
    return render_end_surface();
}

static void run_case(int index, volatile unsigned int *pixels) {
    int error = draw_square(pixels, 0, SIZE, GREEN);
    for (int i = 0; i < cases[index].rows * SIZE; i++)
        pixels[i] = RED;
    if (error == 0)
        error = draw_square(pixels, 16, 48, BLUE);
    PRINTF(error, "%s: scenes", cases[index].name);

    int red = 0, green = 0, blue = 0;
    for (int i = 0; i < PIXELS; i++) {
        const unsigned int pixel = pixels[i];
        red += pixel == RED;
        green += pixel == GREEN;
        blue += pixel == BLUE;
    }
    PRINTF(red, "%s: red pixels", cases[index].name);
    PRINTF(green, "%s: green pixels", cases[index].name);
    PRINTF(blue, "%s: blue pixels", cases[index].name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned int *block =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, CASE_COUNT * SURFACE_BYTES, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    program = render_color_program(NULL);
    PRINT("create the color program", program == NULL ? -1 : 0);
    if (block == NULL || created < 0 || program == NULL)
        test_exit();
    for (int i = 0; i < CASE_COUNT; i++)
        run_case(i, block + i * PIXELS);
    test_exit();
    return 0;
}
