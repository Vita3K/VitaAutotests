// Checks depth and stencil that scenes load and store when they use different parts of the same surface.
// The memory has 128 by 128 samples with a stride of 128, linear, in USER_RW_UNCACHE memory that is new for each case.
// The CPU fills it with a value first. Every scene has force store on and is waited for. It has a surface at one of the
// rows with the same stride, and the size of its render target, which are whole tiles of 32 by 32 samples. A scene
// without force load draws one value over all of its samples. One with force load on only draws over 16 by 16 samples
// of its own surface, from (8, 8) in the second scene and (40, 8) in the third one. Its other samples stay as they are
// in memory, and so do all samples outside of it.
// Nothing reads the memory before the last scene is done.
// Value v is a depth of about v / 255, or a stencil of v. The CPU counts the samples that have the value that was last
// written to their place. The values are 20 or more apart, and a depth can be 1 / 1024 away.
// The cases:
// - "smaller, then all": all samples are drawn, then 64 by 64 are loaded, then all
// - "smaller first, then all": 64 by 64 samples are drawn, then all are loaded
// - "lower half, then all": all samples are drawn, then 128 by 64 from row 64 are loaded, then all
// - "lower half first, then all": 128 by 64 samples from row 64 are drawn, then all are loaded
// - "halves, then all": both halves are drawn by a scene each, then all samples are loaded
// - "all, then halves": all samples are drawn, then each half is loaded by a scene
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 128
#define SAMPLES (SIZE * SIZE)
#define PART_FIRST 8
#define PART 16
#define PART_DISTANCE 32
#define MAX_SCENES 3
#define CPU_VALUE 20
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
// The depth or stencil, and the color surface of the scenes
#define CASE_BYTES (2 * SAMPLES * 4)

static const struct {
    const char *name;
    SceGxmDepthStencilFormat format;
    // Of a sample in memory
    int bytes;
} formats[] = {
    { "D16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16, 2 },
    { "DF32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, 4 },
    { "S8", SCE_GXM_DEPTH_STENCIL_FORMAT_S8, 1 },
};

typedef enum { D16, DF32, S8, FORMATS } format_index;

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
    int first_row, load;
    // 0 means there is no scene
    unsigned int value;
} part_scene;

static const struct {
    const char *name;
    part_scene scenes[MAX_SCENES];
} cases[] = {
    { "smaller, then all", { { ALL, 0, 0, 60 }, { SMALLER, 0, 1, 100 }, { ALL, 0, 1, 140 } } },
    { "smaller first, then all", { { SMALLER, 0, 0, 60 }, { ALL, 0, 1, 100 } } },
    { "lower half, then all", { { ALL, 0, 0, 60 }, { HALF, 64, 1, 100 }, { ALL, 0, 1, 140 } } },
    { "lower half first, then all", { { HALF, 64, 0, 60 }, { ALL, 0, 1, 100 } } },
    { "halves, then all", { { HALF, 0, 0, 60 }, { HALF, 64, 0, 100 }, { ALL, 0, 1, 140 } } },
    { "all, then halves", { { ALL, 0, 0, 60 }, { HALF, 0, 1, 100 }, { HALF, 64, 1, 140 } } },
};

static SceGxmRenderTarget *targets[SHAPES];
static SceGxmFragmentProgram *program;
static unsigned char expected[SAMPLES];

static void fill_memory(format_index format, volatile unsigned char *memory) {
    for (int i = 0; i < SAMPLES; i++) {
        if (format == D16)
            ((volatile unsigned short *)memory)[i] = CPU_VALUE * 0x101;
        else if (format == DF32)
            ((volatile float *)memory)[i] = CPU_VALUE / 255.0f;
        else
            memory[i] = CPU_VALUE;
        expected[i] = CPU_VALUE;
    }
}

static int run_scene(format_index format, int case_index, int index, volatile unsigned char *memory) {
    const part_scene *scene = &cases[case_index].scenes[index];
    const int width = shapes[scene->shape].width, height = shapes[scene->shape].height;
    void *start = (void *)(memory + scene->first_row * SIZE * formats[format].bytes);
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width,
                                       height, width, (void *)(memory + SAMPLES * 4));
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&depth, formats[format].format, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR,
                                              SIZE, format == S8 ? NULL : start, format == S8 ? start : NULL);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    if (scene->load)
        sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    error = render_begin_surface(targets[scene->shape], NULL, &color, &depth, width, height);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontStencilRef(render_context, scene->value);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                              SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    const int first_x = scene->load ? PART_FIRST + (index - 1) * PART_DISTANCE : 0;
    const int first_y = scene->load ? PART_FIRST : 0;
    const int end_x = scene->load ? first_x + PART : width, end_y = scene->load ? first_y + PART : height;
    render_rect(program, first_x, first_y, end_x, end_y, scene->value / 255.0f, 0xFFFFFFFF);
    for (int y = first_y; y < end_y; y++)
        for (int x = first_x; x < end_x; x++)
            expected[(scene->first_row + y) * SIZE + x] = scene->value;
    return render_end_surface();
}

static int is_right(format_index format, const volatile unsigned char *memory, int i) {
    if (format == S8)
        return memory[i] == expected[i];
    const float depth = format == D16 ? ((const volatile unsigned short *)memory)[i] / 65535.0f
                                      : ((const volatile float *)memory)[i];
    const float difference = depth - expected[i] / 255.0f;
    return difference > -1.0f / 1024.0f && difference < 1.0f / 1024.0f;
}

static void run_case(format_index format, int index, volatile unsigned char *memory) {
    fill_memory(format, memory);
    int error = 0;
    for (int i = 0; i < MAX_SCENES && cases[index].scenes[i].value != 0 && error == 0; i++)
        error = run_scene(format, index, i, memory);
    PRINTF(error, "%s, %s: scenes", formats[format].name, cases[index].name);
    if (error < 0)
        return;
    int right = 0;
    for (int i = 0; i < SAMPLES; i++)
        right += is_right(format, memory, i);
    PRINTF(right, "%s, %s: right samples", formats[format].name, cases[index].name);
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
    program = render_color_program(NULL);
    PRINT("create the program", program == NULL ? -1 : 0);
    volatile unsigned char *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                           FORMATS * COUNT(cases) * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (program == NULL || memory == NULL)
        test_exit();

    for (int format = 0; format < FORMATS; format++)
        for (unsigned int i = 0; i < COUNT(cases); i++)
            run_case(format, i, memory + (format * COUNT(cases) + i) * CASE_BYTES);
    test_exit();
    return 0;
}
