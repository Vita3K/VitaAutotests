// Checks the pixels in memory after scenes drew to different parts of the same color surface.
// The memory has 128 by 128 pixels with a stride of 128, linear, in USER_RW_UNCACHE memory that is new for each case.
// The CPU fills it with a value first. Every scene has a surface that starts at one of the rows with the same stride,
// and the size of its render target, which are whole tiles of 32 by 32 pixels. A scene draws one value over all of its
// pixels, or only over 16 by 16 pixels of its own surface, from (8, 8) in the second scene and (40, 8) in the third.
// All pixels that a scene doesn't draw to have to stay as they were in memory. Each scene is waited for, and nothing
// reads the memory before the last one is done.
// Then the CPU counts the pixels that have the value that was last written to their place.
// The cases:
// - "smaller, then all": all pixels are drawn, then a part of a 64 by 64 surface, then a part of all
// - "smaller first, then all": a 64 by 64 surface is drawn, then a part of all
// - "lower half, then all": all pixels are drawn, then a part of the 128 by 64 surface at row 64, then a part of all
// - "lower half first, then all": the 128 by 64 surface at row 64 is drawn, then a part of all
// - "halves, then all": both halves are drawn by a scene each, then a part of all
// - "all, then halves": all pixels are drawn, then a part of each half by a scene
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 128
#define PIXELS (SIZE * SIZE)
#define PART_FIRST 8
#define PART 16
#define PART_DISTANCE 32
#define MAX_SCENES 3
#define CPU_VALUE 0x14
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define CASE_BYTES (PIXELS * 4)

static const struct {
    const char *name;
    SceGxmColorFormat format;
    int bytes;
} formats[] = {
    { "A8B8G8R8", SCE_GXM_COLOR_FORMAT_A8B8G8R8, 4 },
    { "U8", SCE_GXM_COLOR_FORMAT_U8_R, 1 },
};

typedef enum { ALL, SMALLER, HALF, SHAPES } shape_index;

static const struct {
    int width, height;
} shapes[SHAPES] = {
    [ALL] = { 128, 128 },
    [SMALLER] = { 64, 64 },
    [HALF] = { 128, 64 },
};

typedef struct part_scene {
    shape_index shape;
    int first_row, only_part;
    // The value of every byte, 0 means there is no scene
    unsigned int value;
} part_scene;

static const struct {
    const char *name;
    part_scene scenes[MAX_SCENES];
} cases[] = {
    { "smaller, then all", { { ALL, 0, 0, 0x3C }, { SMALLER, 0, 1, 0x64 }, { ALL, 0, 1, 0x8C } } },
    { "smaller first, then all", { { SMALLER, 0, 0, 0x3C }, { ALL, 0, 1, 0x64 } } },
    { "lower half, then all", { { ALL, 0, 0, 0x3C }, { HALF, 64, 1, 0x64 }, { ALL, 0, 1, 0x8C } } },
    { "lower half first, then all", { { HALF, 64, 0, 0x3C }, { ALL, 0, 1, 0x64 } } },
    { "halves, then all", { { HALF, 0, 0, 0x3C }, { HALF, 64, 0, 0x64 }, { ALL, 0, 1, 0x8C } } },
    { "all, then halves", { { ALL, 0, 0, 0x3C }, { HALF, 0, 1, 0x64 }, { HALF, 64, 1, 0x8C } } },
};

static SceGxmRenderTarget *targets[SHAPES];
static SceGxmFragmentProgram *program;
static unsigned char expected[PIXELS];

static int run_scene(int format, int case_index, int index, volatile unsigned char *memory) {
    const part_scene *scene = &cases[case_index].scenes[index];
    const int width = shapes[scene->shape].width, height = shapes[scene->shape].height;
    SceGxmColorSurface color;
    void *start = (void *)(memory + scene->first_row * SIZE * formats[format].bytes);
    int error = sceGxmColorSurfaceInit(&color, formats[format].format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width,
                                       height, SIZE, start);
    if (error == 0)
        error = render_begin_surface(targets[scene->shape], NULL, &color, NULL, width, height);
    if (error < 0)
        return error;
    const int first_x = scene->only_part ? PART_FIRST + (index - 1) * PART_DISTANCE : 0;
    const int first_y = scene->only_part ? PART_FIRST : 0;
    const int end_x = scene->only_part ? first_x + PART : width;
    const int end_y = scene->only_part ? first_y + PART : height;
    render_rect(program, first_x, first_y, end_x, end_y, 0.5f, scene->value * 0x01010101);
    for (int y = first_y; y < end_y; y++)
        for (int x = first_x; x < end_x; x++)
            expected[(scene->first_row + y) * SIZE + x] = scene->value;
    return render_end_surface();
}

static void run_case(int format, int index, volatile unsigned char *memory) {
    const int bytes = formats[format].bytes;
    for (int i = 0; i < PIXELS * bytes; i++)
        memory[i] = CPU_VALUE;
    for (int i = 0; i < PIXELS; i++)
        expected[i] = CPU_VALUE;
    int error = 0;
    for (int i = 0; i < MAX_SCENES && cases[index].scenes[i].value != 0 && error == 0; i++)
        error = run_scene(format, index, i, memory);
    PRINTF(error, "%s, %s: scenes", formats[format].name, cases[index].name);
    if (error < 0)
        return;
    int right = 0;
    for (int i = 0; i < PIXELS; i++) {
        int right_bytes = 0;
        for (int j = 0; j < bytes; j++)
            right_bytes += memory[i * bytes + j] == expected[i];
        right += right_bytes == bytes;
    }
    PRINTF(right, "%s, %s: right pixels", formats[format].name, cases[index].name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    for (int i = 0; i < SHAPES && error == 0; i++)
        error = render_create_target(shapes[i].width, shapes[i].height, &targets[i]);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the program", error);
    volatile unsigned char *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                           COUNT(formats) * COUNT(cases) * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (program == NULL || memory == NULL)
        test_exit();

    for (unsigned int format = 0; format < COUNT(formats); format++)
        for (unsigned int i = 0; i < COUNT(cases); i++)
            run_case(format, i, memory + (format * COUNT(cases) + i) * CASE_BYTES);
    test_exit();
    return 0;
}
