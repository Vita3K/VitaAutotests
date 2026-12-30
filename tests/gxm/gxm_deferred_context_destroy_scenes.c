// A scene with an immediate context before and after a call of sceGxmDestroyDeferredContext with it, which has to fail
// and leave the context usable. gxm_deferred_context_destroy_checks has the errors of that function, without scenes.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 32
#define PIXELS (SIZE * SIZE)
// What the surface holds before each scene
#define NOTHING 0x11111111

static unsigned int *pixels;
static SceGxmRenderTarget *target;
static SceGxmColorSurface surface;
static SceGxmFragmentProgram *program;

static int set_up(void) {
    int error = render_init();
    if (error == 0)
        pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, sizeof(*pixels) * PIXELS, &error);
    if (error == 0)
        error = render_create_target(SIZE, SIZE, &target);
    if (error == 0)
        error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                       SIZE, SIZE, pixels);
    if (error == 0)
        program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    return error;
}

// Fills the surface in a scene and prints how many of its pixels have the color. The test ends when a call fails,
// because the next scene would report the same error
static void draw(const char *name, unsigned int color) {
    for (int i = 0; i < PIXELS; i++)
        pixels[i] = NOTHING;
    int error = render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
    if (error == 0) {
        render_rect(program, 0, 0, SIZE, SIZE, 0.5f, color);
        error = render_end_surface();
    }
    PRINT_NEEDED(error, "%s", name);
    int drawn = 0;
    for (int i = 0; i < PIXELS; i++)
        drawn += pixels[i] == color;
    PRINTF(drawn, "%s: pixels", name);
}

int main(void) {
    PRINT_NEEDED(set_up(), "set up");
    draw("scene", 0xFF00FF00);
    // Without an error the context may be gone
    PRINT_REFUSED(sceGxmDestroyDeferredContext(render_context), "destroy its context as a deferred one");
    draw("scene after that, with another color", 0xFFFF0000);

    test_exit();
    return 0;
}
