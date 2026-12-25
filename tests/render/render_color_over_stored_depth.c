// Checks what a color scene starts from when an earlier scene stored depth to the memory of its color surface.
//
// The surfaces are linear, 32 by 32 pixels with a stride of 32. Each case uses new USER_RW_UNCACHE memory that an
// A8B8G8R8 color surface and a DF32 depth surface with force store on share. Every scene is waited for before the
// next one starts. The first scene clears the color surface to white. The second one draws a rectangle with a depth
// of 0.5 over all of the depth surface, with a color surface in other memory. The third one draws a green rectangle
// over the left half of the shared color surface.
// The left half of the memory must be green and the right half must have the stored depth. In the second case the CPU
// also reads the depth before the third scene.
// The test prints how many pixels have the depth after the second scene, only in the second case, and how many are
// green and how many have the depth at the end.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 32
#define PIXELS (SIZE * SIZE)
#define CASES 2
#define WHITE 0xFFFFFFFFu
#define GREEN 0xFF00FF00u
#define HALF 0x3F000000u

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

// Starts a scene with a color surface at pixels. Returns the first error or 0.
static int begin_scene(volatile unsigned int *pixels, const SceGxmDepthStencilSurface *depth) {
    SceGxmColorSurface color;
    const int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                             SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                             SIZE, SIZE, (void *)pixels);
    return error == 0 ? render_begin_surface(target, NULL, &color, depth, SIZE, SIZE) : error;
}

static int color_scene(volatile unsigned int *pixels, int width, unsigned int color) {
    const int error = begin_scene(pixels, NULL);
    if (error < 0)
        return error;
    render_rect(program, 0, 0, width, SIZE, 0.5f, color);
    return render_end_surface();
}

static int depth_scene(volatile unsigned int *depths, volatile unsigned int *other_pixels) {
    SceGxmDepthStencilSurface depth;
    int error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, (void *)depths, NULL);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = begin_scene(other_pixels, &depth);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    render_rect(program, 0, 0, SIZE, SIZE, 0.5f, WHITE);
    return render_end_surface();
}

static int count(volatile unsigned int *words, unsigned int value) {
    int found = 0;
    for (int i = 0; i < PIXELS; i++)
        found += words[i] == value;
    return found;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    // The shared surface of each case, then the color surface of the depth scenes
    volatile unsigned int *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, (CASES + 1) * PIXELS * 4, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    program = render_color_program(NULL);
    PRINT("create the program", program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || program == NULL)
        test_exit();

    static const char *const names[CASES] = { "depth", "depth that the CPU reads" };
    for (int i = 0; i < CASES; i++) {
        volatile unsigned int *shared = memory + i * PIXELS;
        error = color_scene(shared, SIZE, WHITE);
        if (error == 0)
            error = depth_scene(shared, memory + CASES * PIXELS);
        if (i == 1)
            PRINTF(count(shared, HALF), "%s: pixels with the depth before the last scene", names[i]);
        if (error == 0)
            error = color_scene(shared, SIZE / 2, GREEN);
        PRINTF(error, "%s: scenes", names[i]);
        PRINTF(count(shared, GREEN), "%s: green pixels", names[i]);
        PRINTF(count(shared, HALF), "%s: pixels with the depth", names[i]);
    }
    test_exit();
    return 0;
}
