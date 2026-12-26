// Checks whether the next scene keeps what the CPU wrote to the last row of a color surface.
//
// The surface is A8B8G8R8, linear, 64 pixels wide, at the start of 64 KiB of USER_RW_UNCACHE memory of its own. With
// 16 rows it ends where a page of 4 KiB ends, with 17 its last row is alone in the next page. The CPU writes gray to
// all of it, a scene draws red over all of it, the CPU writes white to the last row, and a second scene draws green to
// rows 0 to 7. Each scene is waited for. In the cases "after a read" the CPU reads the first pixel before it writes.
// The test prints how many of the 64 pixels of the last row have each value after the second scene, and the first
// pixel.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 64
#define BLOCK_SIZE (64 * 1024)
#define CASE_COUNT 4
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define WHITE 0xFFFFFFFFu
#define GRAY 0xFF808080u

static SceGxmFragmentProgram *color_program;

static int run_scene(SceGxmRenderTarget *target, const SceGxmColorSurface *surface, int rows, int last_row,
                     unsigned int value) {
    const int begin = render_begin_surface(target, NULL, surface, NULL, WIDTH, rows);
    if (begin >= 0)
        render_rect(color_program, 0, 0, WIDTH, last_row, 0.5f, value);
    const int end = render_end_surface();
    return begin < 0 ? begin : end;
}

static void run_case(int rows, int read_first, SceGxmRenderTarget *target, volatile unsigned int *pixels) {
    const char *when = read_first ? "after a read" : "without a read";
    for (int i = 0; i < WIDTH * rows; i++)
        pixels[i] = GRAY;
    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH,
                                       rows, WIDTH, (void *)pixels);
    if (error == 0)
        error = run_scene(target, &surface, rows, rows, RED);
    if (read_first)
        PRINTF(pixels[0], "%d rows, %s: first pixel before the CPU write", rows, when);
    volatile unsigned int *last_row = pixels + WIDTH * (rows - 1);
    for (int i = 0; i < WIDTH; i++)
        last_row[i] = WHITE;
    if (error == 0)
        error = run_scene(target, &surface, rows, 8, GREEN);
    PRINTF(error, "%d rows, %s: scenes", rows, when);
    if (error < 0)
        return;

    int white = 0, red = 0;
    for (int i = 0; i < WIDTH; i++) {
        white += last_row[i] == WHITE;
        red += last_row[i] == RED;
    }
    PRINTF(white, "%d rows, %s: white pixels in the last row", rows, when);
    PRINTF(red, "%d rows, %s: red pixels in the last row", rows, when);
    PRINTF(pixels[0], "%d rows, %s: first pixel", rows, when);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned char *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, CASE_COUNT * BLOCK_SIZE, &error);
    PRINT("allocate the memory", error);
    SceGxmRenderTarget *targets[2];
    int created = render_create_target(WIDTH, 16, &targets[0]);
    if (created == 0)
        created = render_create_target(WIDTH, 17, &targets[1]);
    PRINT("create the render targets", created);
    color_program = render_color_program(NULL);
    PRINT("create the program", color_program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || color_program == NULL)
        test_exit();

    for (int i = 0; i < CASE_COUNT; i++)
        run_case(16 + i / 2, i % 2, targets[i / 2], (volatile unsigned int *)(memory + i * BLOCK_SIZE));
    test_exit();
    return 0;
}
