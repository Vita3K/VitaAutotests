// Checks that scenes that draw to a part of a surface keep the rest of it, when many other surfaces were drawn since
// the last scene on it.
// There are 96 linear A8B8G8R8 surfaces of 32 by 32 pixels with a stride of 32, one after the other in USER_RW_UNCACHE
// memory that is new for each case. A scene draws a color of its own over all of each surface, in their order in
// memory. Then more scenes draw 8 by 8 pixels each: the first one on a surface at (4, 4), the second one at (20, 4).
// Each scene is waited for, and the CPU doesn't use the memory before the last one is done. Then it counts the pixels
// of all surfaces that have the color that was last drawn to them, 1024 for each surface.
// The cases:
// - "same order": a block on each surface, in the order they were drawn
// - "opposite order": a block on each surface, the last one that was drawn first
// - "twice": two rounds in the same order
// - "one in two": a block on every second surface
// - "one between all": no such round, but the first surface gets a block each time 48 surfaces were drawn
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SURFACES 96
#define SIZE 32
#define PIXELS (SIZE * SIZE)
#define BLOCK 8
#define CASE_PIXELS (SURFACES * PIXELS)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static const struct {
    const char *name;
    int rounds, backwards, step;
    // The first surface gets a block after this many surfaces, 0 for never
    int first_again;
} cases[] = {
    { "same order", 1, 0, 1, 0 },
    { "opposite order", 1, 1, 1, 0 },
    { "twice", 2, 0, 1, 0 },
    { "one in two", 1, 0, 2, 0 },
    { "one between all", 0, 0, 1, 48 },
};

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static unsigned int expected[CASE_PIXELS];

static unsigned int surface_color(int surface) {
    return 0xFF000000 | (surface + 1) << 16 | (255 - surface) << 8 | (surface * 2 + 1);
}

static unsigned int block_color(int surface, int round) {
    return 0xFF000000 | (surface + 1) << 16 | (surface + 1) << 8 | (round == 0 ? 0xFC : 0xFE);
}

static int draw(volatile unsigned int *memory, int surface, int x, int y, int size, unsigned int color_value) {
    SceGxmColorSurface color;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                       SIZE, SIZE, (void *)(memory + surface * PIXELS));
    if (error == 0)
        error = render_begin_surface(target, NULL, &color, NULL, SIZE, SIZE);
    if (error < 0)
        return error;
    render_rect(program, x, y, x + size, y + size, 0.5f, color_value);
    for (int row = y; row < y + size; row++)
        for (int column = x; column < x + size; column++)
            expected[surface * PIXELS + row * SIZE + column] = color_value;
    return render_end_surface();
}

static int run_scenes(int index, volatile unsigned int *memory) {
    int error = 0, blocks = 0;
    for (int i = 0; i < SURFACES && error == 0; i++) {
        error = draw(memory, i, 0, 0, SIZE, surface_color(i));
        if (error == 0 && cases[index].first_again != 0 && (i + 1) % cases[index].first_again == 0) {
            error = draw(memory, 0, 4 + blocks * 16, 4, BLOCK, block_color(0, blocks));
            blocks++;
        }
    }
    for (int round = 0; round < cases[index].rounds; round++) {
        for (int i = 0; i < SURFACES && error == 0; i += cases[index].step) {
            const int surface = cases[index].backwards ? SURFACES - 1 - i : i;
            error = draw(memory, surface, 4 + round * 16, 4, BLOCK, block_color(surface, round));
        }
    }
    return error;
}

static void run_case(int index, volatile unsigned int *memory) {
    const int error = run_scenes(index, memory);
    PRINTF(error, "%s: scenes", cases[index].name);
    if (error < 0)
        return;
    int right = 0;
    for (int i = 0; i < CASE_PIXELS; i++)
        right += memory[i] == expected[i];
    PRINTF(right, "%s: right pixels", cases[index].name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", error);
    if (error < 0)
        test_exit();
    program = render_color_program(NULL);
    PRINT("create the program", program == NULL ? -1 : 0);
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          COUNT(cases) * CASE_PIXELS * 4, &error);
    PRINT("allocate the memory", error);
    if (program == NULL || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(cases); i++)
        run_case(i, memory + i * CASE_PIXELS);
    test_exit();
    return 0;
}
