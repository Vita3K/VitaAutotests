// Checks that a scene that draws a surface as a texture gets what the CPU wrote to the surface after its last scene.
// The surfaces are A8B8G8R8, in USER_RW_UNCACHE memory mapped for GPU reads and writes: 64x64 pixels linear or tiled,
// or 32x16 linear, which is half of a 4 KiB page. First 4 scenes clear another linear 64x64 surface, and the CPU reads
// that after each. Then a scene clears the surface to a color and sceGxmFinish returns. The CPU reads all of the
// surface or doesn't, and writes another color to all of it. The next scene draws the surface as a texture over the
// other one, and the test prints how many pixels of that have the color the CPU wrote.
#include <stdbool.h>

#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define READS 4
#define GPU_COLOR 0xFF2040C0u
#define CPU_COLOR 0xFFC08020u

static SceGxmRenderTarget *target, *small_target;
static SceGxmFragmentProgram *sample;
// Keeps the reads whose values don't matter
static volatile unsigned int sink;
static const float identity[16] = {
    1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1,
};

// Starts a scene on a surface at pixels. Returns the first error or 0.
static int begin_surface(SceGxmRenderTarget *surface_target, volatile unsigned int *pixels, SceGxmColorSurfaceType type,
                         unsigned int width, unsigned int height) {
    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, type, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                       SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width, height, width, (void *)pixels);
    if (error == 0)
        error = sceGxmBeginScene(render_context, 0, surface_target, NULL, NULL, NULL, &surface, NULL);
    if (error != 0)
        return error;
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, width / 2.0f, width / 2.0f, height / 2.0f, -(height / 2.0f), 0.0f, 1.0f);
    render_set_transform(identity);
    return 0;
}

static void run_case(const char *name, SceGxmColorSurfaceType type, unsigned int width, unsigned int height,
                     bool read) {
    int error = 0;
    volatile unsigned int *surface =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 2 * PIXELS * 4, &error);
    if (surface == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }
    volatile unsigned int *output = surface + PIXELS;
    for (unsigned int i = 0; i < READS && error == 0; i++) {
        error = begin_surface(target, output, SCE_GXM_COLOR_SURFACE_LINEAR, SIZE, SIZE);
        if (error == 0) {
            render_clear(0xFF000000u);
            error = render_end_surface();
        }
        sceGxmFinish(render_context);
        sink = output[0];
    }

    if (error == 0)
        error = begin_surface(width == SIZE ? target : small_target, surface, type, width, height);
    if (error == 0) {
        render_clear(GPU_COLOR);
        error = render_end_surface();
    }
    sceGxmFinish(render_context);
    if (read) {
        for (unsigned int i = 0; i < width * height; i++)
            sink = surface[i];
    }
    for (unsigned int i = 0; i < width * height; i++)
        surface[i] = CPU_COLOR;

    SceGxmTexture texture;
    if (error == 0)
        error = (type == SCE_GXM_COLOR_SURFACE_TILED ? sceGxmTextureInitTiled : sceGxmTextureInitLinear)(
            &texture, (const void *)surface, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, width, height, 0);
    if (error == 0)
        error = begin_surface(target, output, SCE_GXM_COLOR_SURFACE_LINEAR, SIZE, SIZE);
    if (error == 0) {
        render_textured_rect(sample, &texture, -1, 1, 1, -1, 0, 0, 1, 1);
        error = render_end_surface();
    }
    sceGxmFinish(render_context);
    unsigned int written = 0;
    for (unsigned int i = 0; i < PIXELS; i++)
        written += output[i] == CPU_COLOR;
    PRINTF(error, "%s: scenes", name);
    PRINTF(written, "%s: pixels with the color the CPU wrote", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(SIZE, SIZE, &target);
    if (error >= 0)
        error = render_create_target(SIZE / 2, SIZE / 4, &small_target);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    sample = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the program", error);
    if (sample == NULL)
        test_exit();

    run_case("linear, write", SCE_GXM_COLOR_SURFACE_LINEAR, SIZE, SIZE, false);
    run_case("linear, read and write", SCE_GXM_COLOR_SURFACE_LINEAR, SIZE, SIZE, true);
    run_case("tiled, write", SCE_GXM_COLOR_SURFACE_TILED, SIZE, SIZE, false);
    run_case("tiled, read and write", SCE_GXM_COLOR_SURFACE_TILED, SIZE, SIZE, true);
    run_case("small, write", SCE_GXM_COLOR_SURFACE_LINEAR, SIZE / 2, SIZE / 4, false);
    run_case("small, read and write", SCE_GXM_COLOR_SURFACE_LINEAR, SIZE / 2, SIZE / 4, true);
    test_exit();
    return 0;
}
