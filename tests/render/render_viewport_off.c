// Checks where a draw without the viewport transform lands, on surfaces with and without multisampling.
//
// Each scene first covers its render target with gray at a depth of 0.75, with the viewport transform on. Then it draws
// one green rectangle at a depth of 0.5 over rows 8 to 11, from column 4 to 12 columns before the end:
// - "on": the vertices are in clip space, and the viewport covers the target
// - "off": the viewport transform is off, and the vertices have positions in pixels
// The modes:
// - "no multisampling", "2x downscaled" and "4x downscaled": the target has 32 by 32 pixels, and so has the surface
// - "no color surface": the target has 64 by 32 pixels, and so has the depth surface
// - "4x, a pixel per sample": the target has 32 by 32 pixels, and the surface one for each of their samples, 64 by 64
// The color surfaces are linear A8B8G8R8. The depth surface is linear DF32 and is stored. Each scene has
// USER_RW_UNCACHE memory of its own and is waited for. The test prints how many pixels of the surface the rectangle has
// drawn, the first and the last column and row with one, and how many of the other pixels are gray, or have a depth of
// 0.75 without a color surface.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define MAX_SIZE 64
#define MAX_PIXELS (MAX_SIZE * MAX_SIZE)
#define LEFT 4
#define TOP 8
#define RIGHT_GAP 12
#define BOTTOM 12
#define GREEN 0xFF00FF00u
#define GRAY 0xFF808080u
// The floats 0.5 and 0.75
#define DRAWN_DEPTH 0x3F000000u
#define BACKGROUND_DEPTH 0x3F400000u

typedef struct mode {
    const char *name;
    SceGxmMultisampleMode multisample;
    SceGxmColorSurfaceScaleMode scale;
    // The size of the target
    int width, height;
    // How many pixels of the surface a pixel of the target has in each direction
    int size;
    int has_color;
} mode;

static const mode modes[] = {
    { "no multisampling", SCE_GXM_MULTISAMPLE_NONE, SCE_GXM_COLOR_SURFACE_SCALE_NONE, 32, 32, 1, 1 },
    { "2x downscaled", SCE_GXM_MULTISAMPLE_2X, SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE, 32, 32, 1, 1 },
    { "4x downscaled", SCE_GXM_MULTISAMPLE_4X, SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE, 32, 32, 1, 1 },
    { "no color surface", SCE_GXM_MULTISAMPLE_NONE, SCE_GXM_COLOR_SURFACE_SCALE_NONE, 64, 32, 1, 0 },
    { "4x, a pixel per sample", SCE_GXM_MULTISAMPLE_4X, SCE_GXM_COLOR_SURFACE_SCALE_NONE, 32, 32, 2, 1 },
};
#define MODES ((int)(sizeof(modes) / sizeof(modes[0])))

static void check(const char *step, int result) {
    if (result == 0)
        return;
    PRINT(step, result);
    test_exit();
}

static void draw(const mode *mode, int viewport, volatile unsigned int *pixels) {
    // The vertices stay as they are
    static const float identity[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    SceGxmRenderTarget *target = NULL;
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = 0;
    SceGxmFragmentProgram *program = render_color_program_multisample(NULL, mode->multisample, &error);
    if (program == NULL)
        check("create the program", error == 0 ? -1 : error);
    check("create the render target",
          render_create_target_multisample(mode->width, mode->height, mode->multisample, &target));
    const int columns = mode->width * mode->size, rows = mode->height * mode->size;
    if (mode->has_color) {
        check("set up the color surface",
              sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, mode->scale,
                                     SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, columns, rows, columns, (void *)pixels));
    } else {
        check("set up the depth surface",
              sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                            SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, columns, (void *)pixels, NULL));
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    }
    check("begin the scene", render_begin_surface(target, NULL, mode->has_color ? &color : NULL,
                                                  mode->has_color ? NULL : &depth, mode->width, mode->height));
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    render_rect(program, 0, 0, mode->width, mode->height, 0.75f, GRAY);
    if (!viewport) {
        render_set_transform(identity);
        sceGxmSetViewportEnable(render_context, SCE_GXM_VIEWPORT_DISABLED);
    }
    render_rect(program, LEFT, TOP, mode->width - RIGHT_GAP, BOTTOM, 0.5f, GREEN);
    sceGxmSetViewportEnable(render_context, SCE_GXM_VIEWPORT_ENABLED);
    check("end the scene", render_end_surface());
    check("destroy the render target", sceGxmDestroyRenderTarget(target));
}

static void run_case(const mode *mode, int viewport, volatile unsigned int *pixels) {
    draw(mode, viewport, pixels);

    const int columns = mode->width * mode->size, rows = mode->height * mode->size;
    const unsigned int drawn_value = mode->has_color ? GREEN : DRAWN_DEPTH;
    const unsigned int other_value = mode->has_color ? GRAY : BACKGROUND_DEPTH;
    int drawn = 0, others = 0, first_x = MAX_SIZE, last_x = -1, first_y = MAX_SIZE, last_y = -1;
    for (int y = 0; y < rows; y++) {
        for (int x = 0; x < columns; x++) {
            const unsigned int pixel = pixels[y * columns + x];
            others += pixel == other_value;
            if (pixel != drawn_value)
                continue;
            drawn++;
            first_x = x < first_x ? x : first_x;
            last_x = x > last_x ? x : last_x;
            first_y = y < first_y ? y : first_y;
            last_y = y;
        }
    }
    const char *state = viewport ? "on" : "off";
    const char *other_name = mode->has_color ? "gray" : "with a depth of 0.75";
    char line[160];
    const int length = drawn == 0
        ? sceClibSnprintf(line, sizeof(line), "%s, viewport %s: nothing drawn, %d of %d %s\n", mode->name, state,
                          others, columns * rows, other_name)
        : sceClibSnprintf(line, sizeof(line),
                          "%s, viewport %s: %d drawn, columns %d to %d, rows %d to %d, %d others %s\n", mode->name,
                          state, drawn, first_x, last_x, first_y, last_y, others, other_name);
    test_output(line, length);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup != 0)
        test_exit();
    int error = 0;
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          MODES * 2 * MAX_PIXELS * sizeof(*memory), &error);
    PRINT("allocate the memory", error);
    if (memory == NULL)
        test_exit();

    for (int i = 0; i < MODES; i++) {
        for (int viewport = 1; viewport >= 0; viewport--) {
            run_case(&modes[i], viewport, memory);
            memory += MAX_PIXELS;
        }
    }
    test_exit();
    return 0;
}
