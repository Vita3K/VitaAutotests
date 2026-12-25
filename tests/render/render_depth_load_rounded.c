// Checks how the depth a scene draws compares to the same depth from the scene before, when that one stored it and this
// one loads it. The depth test uses 32 bit floats, but the D16 and S8D24 formats only keep 16 or 24 bits in memory.
// Nothing else reads or writes the depth between the scenes.
// Every surface is linear, 32 by 32 pixels, in USER_RW_UNCACHE memory. The color surface is A8B8G8R8, and no stencil is
// used. The first scene has force store on and draws a depth to each row of 8 pixels: 3/16, or 3/16 and a quarter, a
// half or three quarters of the step between two depths of the format. For DF32 the step is the one of D16. The next
// scene starts once that one is done. It has force load on, and draws the same depths again without writing them. In
// each row it draws three rectangles of 8 by 8 pixels, with the depth tests EQUAL, LESS and GREATER.
// The test prints how many pixels of each rectangle pass.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 32
#define PIXELS (SIZE * SIZE)
#define BLOCK 8
#define ROWS (SIZE / BLOCK)
// The depth and the color surface
#define CASE_BYTES (2 * PIXELS * 4)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static const struct {
    const char *name;
    SceGxmDepthStencilFormat format;
    float step;
} formats[] = {
    { "D16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16, 1.0f / (1 << 16) },
    { "S8D24", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, 1.0f / (1 << 24) },
    { "DF32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, 1.0f / (1 << 16) },
};

static const struct {
    const char *name;
    SceGxmDepthFunc func;
} tests[] = {
    { "EQUAL", SCE_GXM_DEPTH_FUNC_EQUAL },
    { "LESS", SCE_GXM_DEPTH_FUNC_LESS },
    { "GREATER", SCE_GXM_DEPTH_FUNC_GREATER },
};

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

// Exact as a float for every format
static float row_depth(int format, int row) {
    return 0.1875f + row * 0.25f * formats[format].step;
}

static int run_scenes(int format, volatile unsigned int *depth_memory, volatile unsigned int *color_memory) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                       SIZE, SIZE, (void *)color_memory);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&depth, formats[format].format, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR,
                                              SIZE, (void *)depth_memory, NULL);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = render_begin_surface(target, NULL, &color, &depth, SIZE, SIZE);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    render_rect(program, 0, 0, SIZE, SIZE, 0.5f, 0xFF000000);
    for (int row = 0; row < ROWS; row++)
        render_rect(program, 0, row * BLOCK, SIZE, (row + 1) * BLOCK, row_depth(format, row), 0xFF000000);
    error = render_end_surface();
    if (error < 0)
        return error;

    sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    error = render_begin_surface(target, NULL, &color, &depth, SIZE, SIZE);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    render_rect(program, 0, 0, SIZE, SIZE, 0.5f, 0xFF000000);
    for (unsigned int i = 0; i < COUNT(tests); i++) {
        sceGxmSetFrontDepthFunc(render_context, tests[i].func);
        for (int row = 0; row < ROWS; row++)
            render_rect(program, i * BLOCK, row * BLOCK, (i + 1) * BLOCK, (row + 1) * BLOCK, row_depth(format, row),
                        0xFFFFFFFF);
    }
    return render_end_surface();
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    program = render_color_program(NULL);
    PRINT("create the program", program == NULL ? -1 : 0);
    int error = 0;
    volatile unsigned int *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, COUNT(formats) * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (created < 0 || program == NULL || memory == NULL)
        test_exit();

    for (unsigned int format = 0; format < COUNT(formats); format++) {
        volatile unsigned int *depth = memory + format * CASE_BYTES / 4, *color = depth + PIXELS;
        error = run_scenes(format, depth, color);
        PRINTF(error, "%s: scenes", formats[format].name);
        if (error < 0)
            continue;
        for (int row = 0; row < ROWS; row++) {
            for (unsigned int i = 0; i < COUNT(tests); i++) {
                int passed = 0;
                for (int y = 0; y < BLOCK; y++)
                    for (int x = 0; x < BLOCK; x++)
                        passed += color[(row * BLOCK + y) * SIZE + i * BLOCK + x] == 0xFFFFFFFF;
                PRINTF(passed, "%s, %d quarters of a step: pixels that pass %s", formats[format].name, row,
                       tests[i].name);
            }
        }
    }
    test_exit();
    return 0;
}
