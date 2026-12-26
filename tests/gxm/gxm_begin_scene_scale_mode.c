// Whether a scene uses the scale mode that sceGxmColorSurfaceSetScaleMode gives a color surface.
//
// The render target has 64 by 64 pixels with 2x multisampling, which only takes a color surface with MSAA downscale,
// and the color surface has 64 by 64 pixels. It is made without downscale, then gets downscale, then loses it again.
// A scene that begins draws one rectangle over the whole surface.
// It prints the scale mode and the result of the begin each time, and whether the rectangle was drawn.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define BLOCK_SIZE (64 * 1024)
#define COLOR 0xFF804020

static SceGxmRenderTarget *target;
static SceGxmColorSurface surface;
static SceGxmFragmentProgram *program;
static unsigned int *pixels;

static void scene(const char *name) {
    PRINTF(sceGxmColorSurfaceGetScaleMode(&surface), "%s: scale mode", name);
    memset(pixels, 0x5A, BLOCK_SIZE);
    const int begin = render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
    PRINTF(begin, "%s: begin a scene", name);
    if (begin >= 0)
        render_rect(program, 0, 0, SIZE, SIZE, 0.5f, COLOR);
    render_end_surface();
    int drawn = 1;
    for (int i = 0; i < SIZE * SIZE; i++)
        drawn &= pixels[i] == COLOR;
    PRINTF(drawn, "%s: every pixel is drawn", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the surface memory", error);
    const int created = render_create_target_multisample(SIZE, SIZE, SCE_GXM_MULTISAMPLE_2X, &target);
    PRINT("create the render target", created);
    program = render_color_program_multisample(NULL, SCE_GXM_MULTISAMPLE_2X, &error);
    PRINT("make the program", error);
    if (pixels == NULL || created < 0 || program == NULL)
        test_exit();
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                            SIZE, SIZE, SIZE, pixels);
    PRINT("initialize the surface", init);

    scene("made without downscale");
    sceGxmColorSurfaceSetScaleMode(&surface, SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE);
    scene("set to downscale");
    sceGxmColorSurfaceSetScaleMode(&surface, SCE_GXM_COLOR_SURFACE_SCALE_NONE);
    scene("set to none");
    test_exit();
    return 0;
}
