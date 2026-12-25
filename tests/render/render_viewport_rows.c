// Checks which rows of its surfaces a scene draws to, with the viewport down, up or off, with and without a region
// clip, when it has as many rows as the scene before it on the same memory and when it has half of them.
//
// The surfaces are linear, 32 pixels wide with a stride of 32, in USER_RW_UNCACHE memory: an A8B8G8R8 color surface
// and a D16 depth surface with force store on and force load off. Each case uses new memory. The first scene has 128
// rows and draws green over all of them at depth 0.25. The second scene starts at the same addresses, with 128 or 64
// rows, a background depth of 1 and the depth test LESS_EQUAL, and draws red over all of its surface at depth 0.5. So
// it only draws where the depth of the first scene is gone. Its viewport is over its surface:
// - "down": the y scale is negative, as in most programs
// - "up": the y scale is positive
// - "off": the viewport transform is off, and the vertices have positions in pixels
// The region clip is OUTSIDE rows 32 to 63, which are whole tiles, or none.
//
// The test prints how many pixels of rows 0 to 31, 32 to 63 and 64 to 127 are red and how many have the depth of the
// second scene, and for a second scene of 64 rows how many of rows 64 to 127 still have the depth of the first.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 32
#define ROWS 128
#define CLIP_START 32
#define CLIP_END 64
// The color surface and the depth surface
#define COLOR_BYTES (WIDTH * ROWS * 4)
#define CASE_BYTES (2 * COLOR_BYTES)
#define GREEN 0xFF00FF00u
#define RED 0xFF0000FFu
#define FIRST_DEPTH 0x4000
#define SECOND_DEPTH 0x8000

typedef enum { DOWN, UP, OFF, VIEWPORT_COUNT } viewport;

static const char *viewport_names[VIEWPORT_COUNT] = { "down", "up", "off" };
static const int part_starts[] = { 0, CLIP_START, CLIP_END, ROWS };

static SceGxmRenderTarget *targets[2];
static SceGxmFragmentProgram *program;

static void set_viewport(viewport direction, int rows) {
    // From pixels to where the viewport takes them back to the same pixels
    static float matrix[16];
    const float y_scale = direction == UP ? rows / 2.0f : -rows / 2.0f;
    const float down[16] = { 2.0f / WIDTH, 0, 0, 0, 0, 1 / y_scale, 0, 0, 0, 0, 1, 0, -1, direction == UP ? -1 : 1,
                             0, 1 };
    const float off[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    for (int i = 0; i < 16; i++)
        matrix[i] = direction == OFF ? off[i] : down[i];
    render_set_transform(matrix);
    sceGxmSetViewport(render_context, WIDTH / 2.0f, WIDTH / 2.0f, rows / 2.0f, y_scale, 0.0f, 1.0f);
    sceGxmSetViewportEnable(render_context, direction == OFF ? SCE_GXM_VIEWPORT_DISABLED : SCE_GXM_VIEWPORT_ENABLED);
}

// Runs one scene and waits for it. Returns the first error or 0.
static int run_scene(volatile unsigned char *memory, int rows, viewport direction, int clip, unsigned int depth_value,
                     unsigned int color_value) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH,
                                       rows, WIDTH, (void *)memory);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_D16,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, WIDTH,
                                              (void *)(memory + COLOR_BYTES), NULL);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = render_begin_surface(targets[rows == ROWS], NULL, &color, &depth, WIDTH, rows);
    if (error < 0)
        return error;
    set_viewport(direction, rows);
    sceGxmSetRegionClip(render_context, clip ? SCE_GXM_REGION_CLIP_OUTSIDE : SCE_GXM_REGION_CLIP_NONE, 0, CLIP_START,
                        WIDTH - 1, CLIP_END - 1);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
    render_rect(program, 0, 0, WIDTH, rows, depth_value / 65536.0f, color_value);
    return render_end_surface();
}

static void run_case(volatile unsigned char *memory, int rows, viewport direction, int clip) {
    const char *clip_name = clip ? "clip" : "no clip";
    int error = run_scene(memory, ROWS, DOWN, 0, FIRST_DEPTH, GREEN);
    if (error == 0)
        error = run_scene(memory, rows, direction, clip, SECOND_DEPTH, RED);
    PRINTF(error, "%d rows, %s, %s: scenes", rows, viewport_names[direction], clip_name);
    if (error < 0)
        return;

    const volatile unsigned int *colors = (const volatile unsigned int *)memory;
    const volatile unsigned short *depths = (const volatile unsigned short *)(memory + COLOR_BYTES);
    for (int part = 0; part < 3; part++) {
        int red = 0, second = 0, first = 0;
        for (int i = part_starts[part] * WIDTH; i < part_starts[part + 1] * WIDTH; i++) {
            red += colors[i] == RED;
            second += depths[i] == SECOND_DEPTH;
            first += depths[i] == FIRST_DEPTH;
        }
        const int start = part_starts[part];
        PRINTF(red, "%d rows, %s, %s: red from row %d", rows, viewport_names[direction], clip_name, start);
        PRINTF(second, "%d rows, %s, %s: new depths from row %d", rows, viewport_names[direction], clip_name, start);
        // Whether a scene stores tiles without draws is up to the GPU
        if (start >= rows)
            PRINTF(first, "%d rows, %s, %s: old depths from row %d", rows, viewport_names[direction], clip_name, start);
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned char *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                           2 * VIEWPORT_COUNT * 2 * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    int created = render_create_target(WIDTH, ROWS / 2, &targets[0]);
    if (created == 0)
        created = render_create_target(WIDTH, ROWS, &targets[1]);
    PRINT("create the render targets", created);
    program = render_color_program(NULL);
    PRINT("create the color program", program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || program == NULL)
        test_exit();

    for (int half = 0; half < 2; half++)
        for (int direction = 0; direction < VIEWPORT_COUNT; direction++)
            for (int clip = 0; clip < 2; clip++) {
                run_case(memory, half ? ROWS / 2 : ROWS, direction, clip);
                memory += CASE_BYTES;
            }
    test_exit();
    return 0;
}
