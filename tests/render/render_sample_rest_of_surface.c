// Checks what a texture samples from the second half of a surface that a scene only drew the first half of.
// Every surface is A8B8G8R8, 64 pixels wide and 128 tall in USER_RW_UNCACHE memory that is new for each case, once
// linear, once tiled and once swizzled. A scene fills all of it with one color. Then a scene fills the first half, as a
// surface at the same address with 64 rows, with another color. In some cases the CPU fills the memory of the second
// half before or after this scene, or another scene does, as a surface of its own that starts there. In the last case
// the CPU reads the first pixel after the first scene too. Each scene is waited for before the CPU uses the memory or
// the next one starts. Then a scene draws a texture of all 128 rows 1:1 with point filtering over a linear output, and
// the test counts the pixels in each half of the output that have the color written there last.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 64
#define HEIGHT 128
#define HALF (HEIGHT / 2)
#define PIXELS (WIDTH * HEIGHT)
#define HALF_PIXELS (WIDTH * HALF)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
// A8B8G8R8 colors, with every byte 0x00 or 0xFF and alpha 0xFF
#define FIRST_COLOR 0xFFFF0000u
#define HALF_COLOR 0xFF00FF00u
#define REST_COLOR 0xFF0000FFu

typedef struct surface_layout {
    const char *name;
    SceGxmColorSurfaceType type;
    int (*init_texture)(SceGxmTexture *texture, const void *data, SceGxmTextureFormat format, unsigned int width,
                        unsigned int height, unsigned int mip_count);
} surface_layout;

static const surface_layout layouts[] = {
    { "linear", SCE_GXM_COLOR_SURFACE_LINEAR, sceGxmTextureInitLinear },
    { "tiled", SCE_GXM_COLOR_SURFACE_TILED, sceGxmTextureInitTiled },
    { "swizzled", SCE_GXM_COLOR_SURFACE_SWIZZLED, sceGxmTextureInitSwizzled },
};

typedef enum { NO_WRITE, CPU_BEFORE, CPU_AFTER, SCENE_BEFORE, SCENE_AFTER, SCENE_AFTER_READ, WRITES } rest_write;

static const char *const write_names[WRITES] = {
    [NO_WRITE] = "no write",
    [CPU_BEFORE] = "CPU before",
    [CPU_AFTER] = "CPU after",
    [SCENE_BEFORE] = "scene before",
    [SCENE_AFTER] = "scene after",
    [SCENE_AFTER_READ] = "scene after a read",
};

static SceGxmRenderTarget *whole_target, *half_target;
static SceGxmFragmentProgram *color_program, *texture_program;

static int init_surface(SceGxmColorSurface *surface, SceGxmColorSurfaceType type, volatile unsigned int *memory,
                        int height) {
    return sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, type, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                  SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH, height, WIDTH, (void *)memory);
}

// Fills the first height rows of the surface at memory in a scene that is waited for. Returns the first error or 0.
static int fill_rows(SceGxmColorSurfaceType type, volatile unsigned int *memory, int height, unsigned int color) {
    SceGxmRenderTarget *target = height == HEIGHT ? whole_target : half_target;
    SceGxmColorSurface surface;
    int error = init_surface(&surface, type, memory, height);
    if (error == 0)
        error = render_begin_surface(target, NULL, &surface, NULL, WIDTH, height);
    if (error < 0)
        return error;
    render_rect(color_program, 0, 0, WIDTH, height, 0.5f, color);
    return render_end_surface();
}

// Fills the second half of the surface at memory. Returns the first error or 0.
static int fill_rest(SceGxmColorSurfaceType type, volatile unsigned int *memory, int by_cpu) {
    if (!by_cpu)
        return fill_rows(type, memory + HALF_PIXELS, HALF, REST_COLOR);
    for (int i = HALF_PIXELS; i < PIXELS; i++)
        memory[i] = REST_COLOR;
    return 0;
}

// Draws the whole texture at memory 1:1 over output in a scene that is waited for. Returns the first error or 0.
static int sample_surface(const surface_layout *layout, volatile unsigned int *memory, volatile unsigned int *output) {
    SceGxmTexture texture;
    int error
        = layout->init_texture(&texture, (const void *)memory, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, WIDTH, HEIGHT, 0);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    SceGxmColorSurface surface;
    if (error == 0)
        error = init_surface(&surface, SCE_GXM_COLOR_SURFACE_LINEAR, output, HEIGHT);
    if (error == 0)
        error = render_begin_surface(whole_target, NULL, &surface, NULL, WIDTH, HEIGHT);
    if (error < 0)
        return error;
    render_textured_rect(texture_program, &texture, 0, 0, WIDTH, HEIGHT, 0, 0, 1, 1);
    return render_end_surface();
}

static unsigned int count_pixels(const volatile unsigned int *pixels, unsigned int color) {
    unsigned int count = 0;
    for (int i = 0; i < HALF_PIXELS; i++)
        count += pixels[i] == color;
    return count;
}

static void run_case(const surface_layout *layout, rest_write write, volatile unsigned int *memory,
                     volatile unsigned int *output) {
    int error = fill_rows(layout->type, memory, HEIGHT, FIRST_COLOR);
    if (write == SCENE_AFTER_READ)
        PRINTF(memory[0], "%s, %s: first pixel after the first scene", layout->name, write_names[write]);
    if (error == 0 && (write == CPU_BEFORE || write == SCENE_BEFORE))
        error = fill_rest(layout->type, memory, write == CPU_BEFORE);
    if (error == 0)
        error = fill_rows(layout->type, memory, HALF, HALF_COLOR);
    if (error == 0 && write >= CPU_AFTER && write != SCENE_BEFORE)
        error = fill_rest(layout->type, memory, write == CPU_AFTER);
    if (error == 0)
        error = sample_surface(layout, memory, output);
    PRINTF(error, "%s, %s: scenes", layout->name, write_names[write]);
    if (error < 0)
        return;
    const unsigned int first = count_pixels(output, HALF_COLOR);
    const unsigned int second = count_pixels(output + HALF_PIXELS, write == NO_WRITE ? FIRST_COLOR : REST_COLOR);
    PRINTF(first, "%s, %s: right pixels in the first half", layout->name, write_names[write]);
    PRINTF(second, "%s, %s: right pixels in the second half", layout->name, write_names[write]);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(WIDTH, HEIGHT, &whole_target);
    if (error == 0)
        error = render_create_target(WIDTH, HALF, &half_target);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    color_program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    if (color_program != NULL)
        texture_program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the programs", error);
    volatile unsigned int *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                COUNT(layouts) * WRITES * 2 * PIXELS * sizeof(unsigned int), &error);
    PRINT("allocate the memory", error);
    if (color_program == NULL || texture_program == NULL || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(layouts); i++) {
        for (int write = NO_WRITE; write < WRITES; write++, memory += 2 * PIXELS)
            run_case(&layouts[i], write, memory, memory + PIXELS);
    }
    test_exit();
    return 0;
}
