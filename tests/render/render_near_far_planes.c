// Checks where the near and the far plane cut what a scene draws. It draws where z / w is from -1 to 1, whatever the
// viewport does to z.
// The color surface is A8B8G8R8, 128 by 32 pixels with a stride of 128, linear, in USER_RW_UNCACHE memory that is new
// for each case and starts as zeros. There is no depth stencil surface. A case has a z offset and a z scale of the
// viewport, and a w that all vertices have.
// - The first scene draws 8 rectangles of 16 by 32 pixels next to each other. All vertices of each have the same z,
//   which is z / w times w. The CPU counts the pixels of each that were drawn, of 512.
// - The second scene draws one rectangle over the whole surface, whose z / w goes from -3 at the left to 5 at the
//   right, so it is -1 at column 32 and 1 at column 64. The CPU prints the first column that was drawn in row 16 and
//   the first one after it that wasn't, in units of 4 columns rounded to the closest, and how many were drawn after.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 128
#define HEIGHT 32
#define PIXELS (WIDTH * HEIGHT)
#define BLOCK 16
#define BLOCKS 8
#define GREEN 0xFF00FF00u
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static const struct {
    const char *name;
    float z_offset, z_scale, w;
} cases[] = {
    { "offset 0, scale 1, w 1", 0.0f, 1.0f, 1.0f },
    { "offset 0.5, scale 0.5, w 1", 0.5f, 0.5f, 1.0f },
    { "offset 1, scale -1, w 1", 1.0f, -1.0f, 1.0f },
    { "offset 0, scale 1, w 2", 0.0f, 1.0f, 2.0f },
    { "offset 0.5, scale 0.5, w 2", 0.5f, 0.5f, 2.0f },
};

static const struct {
    const char *name;
    float value;
} depths[BLOCKS] = {
    { "-4", -4.0f },   { "-1.1", -1.1f }, { "-0.9", -0.9f }, { "0", 0.0f },
    { "0.9", 0.9f },   { "1.1", 1.1f },   { "2", 2.0f },     { "4", 4.0f },
};

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static float matrix[16];

static int begin_scene(int index, volatile unsigned int *memory) {
    SceGxmColorSurface color;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH,
                                       HEIGHT, WIDTH, (void *)memory);
    if (error == 0)
        error = render_begin_surface(target, NULL, &color, NULL, WIDTH, HEIGHT);
    if (error < 0)
        return error;
    sceGxmSetViewport(render_context, WIDTH / 2.0f, WIDTH / 2.0f, HEIGHT / 2.0f, -(HEIGHT / 2.0f),
                      cases[index].z_offset, cases[index].z_scale);
    // The position is in pixels, and z is z / w. All of it is times w.
    const float w = cases[index].w;
    matrix[0] = 2.0f / WIDTH * w;
    matrix[5] = -2.0f / HEIGHT * w;
    matrix[10] = w;
    matrix[12] = -w;
    matrix[13] = w;
    matrix[15] = w;
    render_set_transform(matrix);
    return 0;
}

static int end_scene(void) {
    const int error = render_end_surface();
    render_set_transform(NULL);
    return error;
}

static void run_case(int index, volatile unsigned int *memory) {
    const char *name = cases[index].name;
    for (int i = 0; i < 2 * PIXELS; i++)
        memory[i] = 0;
    int error = begin_scene(index, memory);
    if (error == 0) {
        for (int i = 0; i < BLOCKS; i++)
            render_rect(program, i * BLOCK, 0, (i + 1) * BLOCK, HEIGHT, depths[i].value, GREEN);
        error = end_scene();
    }
    if (error == 0)
        error = begin_scene(index, memory + PIXELS);
    if (error == 0) {
        const render_color_vertex vertices[4] = {
            { 0, 0, -3.0f, GREEN },
            { WIDTH, 0, 5.0f, GREEN },
            { 0, HEIGHT, -3.0f, GREEN },
            { WIDTH, HEIGHT, 5.0f, GREEN },
        };
        render_colored(program, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, vertices, 4);
        error = end_scene();
    }
    PRINTF(error, "%s: scenes", name);
    if (error < 0)
        return;

    for (int i = 0; i < BLOCKS; i++) {
        int drawn = 0;
        for (int y = 0; y < HEIGHT; y++)
            for (int x = i * BLOCK; x < (i + 1) * BLOCK; x++)
                drawn += memory[y * WIDTH + x] == GREEN;
        PRINTF(drawn, "%s, z / w %s: drawn pixels", name, depths[i].name);
    }
    const volatile unsigned int *row = memory + PIXELS + HEIGHT / 2 * WIDTH;
    int first = 0, drawn_after = 0;
    while (first < WIDTH && row[first] != GREEN)
        first++;
    int end = first;
    while (end < WIDTH && row[end] == GREEN)
        end++;
    for (int x = end; x < WIDTH; x++)
        drawn_after += row[x] == GREEN;
    PRINTF((first + 2) / 4, "%s, slope: first drawn column / 4", name);
    PRINTF((end + 2) / 4, "%s, slope: first column after it that is not drawn / 4", name);
    PRINTF(drawn_after, "%s, slope: columns drawn after that", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", error);
    if (error < 0)
        test_exit();
    program = render_color_program(NULL);
    PRINT("create the program", program == NULL ? -1 : 0);
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          COUNT(cases) * 2 * PIXELS * 4, &error);
    PRINT("allocate the memory", error);
    if (program == NULL || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(cases); i++)
        run_case(i, memory + i * 2 * PIXELS);
    test_exit();
    return 0;
}
