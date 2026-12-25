// Checks that a force load gets the depth that a scene stored, when a scene without draws used the same surface since.
//
// The depth surface is DF32, the color surface A8B8G8R8, both linear, 32 by 32 pixels with a stride of 32, in new
// USER_RW_UNCACHE memory. Each scene is waited for before the next one starts:
// - the first one has force store on and draws a rectangle at depth 0.25 over everything
// - the second one has force load and force store off and draws nothing
// - the third one has force load on. It draws a white rectangle over everything at depth 0.5, then a green one over the
//   left half at depth 0.125, both with the depth function less, over black pixels.
// The test prints how many pixels are white, green and black after the third scene.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 32
#define PIXELS (SIZE * SIZE)
#define WHITE 0xFFFFFFFFu
#define GREEN 0xFF00FF00u
#define BLACK 0xFF000000u

static volatile unsigned int *color_pixels, *depths;
static SceGxmRenderTarget *target;

static int begin_scene(int load, int store) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                       SIZE, (void *)color_pixels);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, (void *)depths, NULL);
    if (error < 0)
        return error;
    if (load)
        sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    if (store)
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    return render_begin_surface(target, NULL, &color, &depth, SIZE, SIZE);
}

static int count(unsigned int color) {
    int pixels = 0;
    for (int i = 0; i < PIXELS; i++)
        pixels += color_pixels[i] == color;
    return pixels;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    color_pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 2 * PIXELS * 4, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    SceGxmFragmentProgram *program = render_color_program(NULL);
    PRINT("create the program", program == NULL ? -1 : 0);
    if (color_pixels == NULL || created < 0 || program == NULL)
        test_exit();
    depths = color_pixels + PIXELS;

    error = begin_scene(0, 1);
    if (error == 0) {
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        render_rect(program, 0, 0, SIZE, SIZE, 0.25f, BLACK);
        error = render_end_surface();
    }
    PRINT("store the depth 0.25", error);
    error = begin_scene(0, 0);
    if (error == 0)
        error = render_end_surface();
    PRINT("draw nothing", error);
    error = begin_scene(1, 0);
    if (error == 0) {
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_LESS);
        render_rect(program, 0, 0, SIZE, SIZE, 0.5f, WHITE);
        render_rect(program, 0, 0, SIZE / 2, SIZE, 0.125f, GREEN);
        error = render_end_surface();
    }
    PRINT("load the depth and draw behind and in front of it", error);
    PRINT("white pixels, behind it", count(WHITE));
    PRINT("green pixels, in front of it", count(GREEN));
    PRINT("black pixels, without a draw", count(BLACK));
    test_exit();
    return 0;
}
