// Checks whether a scene keeps what the CPU wrote to a color surface, when the scenes before and after the write only
// draw to its first half.
//
// The surface is A8B8G8R8, linear, 64 by 64 pixels, in USER_RW_UNCACHE memory that is new for each case. The CPU writes
// gray to all of it first. The scenes draw a value over all of a render target of 64x32, or of 64x64 where noted, and
// each is waited for. After them the CPU reads the first pixel, then writes white to rows 4 to 7. The last scene has a
// render target of 64x32 and draws green to rows 16 to 31. The cases differ in the scenes before the CPU write:
// - "one scene": red
// - "two scenes": blue, then red
// - "read between two scenes": blue, a CPU read of the first pixel, then red
// - "whole surface first": blue with a render target of 64x64, then red
// - "read after the whole surface": the same, with a CPU read of the first pixel between them
// The test prints how many pixels of rows 0 to 31 and of rows 32 to 63 have each value.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define HALF 32
#define SURFACE_BYTES (SIZE * SIZE * 4)
#define VALUE_COUNT 5
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u
#define WHITE 0xFFFFFFFFu
#define GRAY 0xFF808080u

static const struct {
    const char *name;
    // The rows of a scene that draws blue, 0 for none
    int first_rows;
    int read_between;
} cases[] = {
    { "one scene", 0, 0 },
    { "two scenes", HALF, 0 },
    { "read between two scenes", HALF, 1 },
    { "whole surface first", SIZE, 0 },
    { "read after the whole surface", SIZE, 1 },
};
#define CASE_COUNT (int)(sizeof(cases) / sizeof(cases[0]))

static const struct {
    const char *name;
    unsigned int value;
} values[VALUE_COUNT] = { { "gray", GRAY }, { "blue", BLUE }, { "red", RED }, { "white", WHITE }, { "green", GREEN } };

static SceGxmRenderTarget *half_target, *whole_target;
static SceGxmFragmentProgram *color_program;

// Draws value from first_row to the end of a render target with this many rows, and waits for the GPU
static int run_scene(const SceGxmColorSurface *surface, int rows, int first_row, unsigned int value) {
    const int error = render_begin_surface(rows == SIZE ? whole_target : half_target, NULL, surface, NULL, SIZE, rows);
    if (error < 0)
        return error;
    render_rect(color_program, 0, first_row, SIZE, rows, 0.5f, value);
    return render_end_surface();
}

static void run_case(int index, volatile unsigned int *pixels) {
    const char *name = cases[index].name;
    for (int i = 0; i < SIZE * SIZE; i++)
        pixels[i] = GRAY;

    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                       SIZE, SIZE, (void *)pixels);
    if (error == 0 && cases[index].first_rows > 0)
        error = run_scene(&surface, cases[index].first_rows, 0, BLUE);
    if (cases[index].read_between)
        PRINTF(pixels[0], "%s: first pixel after the first scene", name);
    if (error == 0)
        error = run_scene(&surface, HALF, 0, RED);
    PRINTF(pixels[0], "%s: first pixel before the CPU write", name);
    for (int i = 4 * SIZE; i < 8 * SIZE; i++)
        pixels[i] = WHITE;
    if (error == 0)
        error = run_scene(&surface, HALF, HALF / 2, GREEN);
    PRINTF(error, "%s: scenes", name);
    if (error < 0)
        return;

    for (int half = 0; half < 2; half++) {
        for (int value = 0; value < VALUE_COUNT; value++) {
            int count = 0;
            for (int i = half * HALF * SIZE; i < (half + 1) * HALF * SIZE; i++)
                count += pixels[i] == values[value].value;
            PRINTF(count, "%s: %s pixels in rows %s", name, values[value].name, half == 0 ? "0 to 31" : "32 to 63");
        }
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned char *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, CASE_COUNT * SURFACE_BYTES, &error);
    PRINT("allocate the memory", error);
    int created = render_create_target(SIZE, HALF, &half_target);
    if (created == 0)
        created = render_create_target(SIZE, SIZE, &whole_target);
    PRINT("create the render targets", created);
    color_program = render_color_program(NULL);
    PRINT("create the program", color_program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || color_program == NULL)
        test_exit();

    for (int i = 0; i < CASE_COUNT; i++)
        run_case(i, (volatile unsigned int *)(memory + i * SURFACE_BYTES));
    test_exit();
    return 0;
}
