// Checks which 16 bit value a depth is stored as in a D16 surface, and which depth a load gives for one. The color
// surface is a linear A8B8G8R8 surface of 64 by 64 pixels and the depth stencil surface a linear D16 surface of 64 by
// 64 samples with no stencil data, in USER_RW_UNCACHE blocks. Each scene has color memory of its own. Force store is on
// and the background depth is 1.
// The first scene has force load off. With the depth test ALWAYS and depth writes on it draws a flat rectangle of 8 by
// 8 pixels, 8 to a row from (0, 0), for each depth of a list. The depths tell apart a scale of 2^16 or 2^16 - 1, and
// rounding to nearest, half up or down. The test prints the depth in memory at the centre pixel (4, 4) of each.
// The second scene has force load on. The CPU fills the depth surface before it, each 8 pixel wide column with another
// value. With the depth test EQUAL and depth writes off it draws a flat rectangle of 8 by 8 pixels for each value and
// each depth it may load as: value / 2^16, value / (2^16 - 1) and (value + 0.5) / 2^16. The test prints which of the
// three pass at the centre pixel, as the bits 0, 1 and 2.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define CELL 8u
#define COLUMNS (SIZE / CELL)
#define BLACK 0xFF000000u
#define GREEN 0xFF00FF00u
#define STEP (1.0f / 65536.0f)
#define M 65535.0f

typedef struct depth_case {
    const char *name;
    float z;
} depth_case;

static const depth_case cases[] = {
    { "0", 0.0f },
    { "0.25", 0.25f },
    { "0.5", 0.5f },
    { "0.75", 0.75f },
    { "1", 1.0f },
    { "0.25 / 2^16", 0.25f * STEP },
    { "0.5 / 2^16", 0.5f * STEP },
    { "0.75 / 2^16", 0.75f * STEP },
    { "1 / 2^16", STEP },
    { "1.5 / 2^16", 1.5f * STEP },
    { "(2^14 + 0.25) / 2^16", 0.25f + 0.25f * STEP },
    { "(2^14 + 0.5) / 2^16", 0.25f + 0.5f * STEP },
    { "(2^14 + 0.75) / 2^16", 0.25f + 0.75f * STEP },
    { "(2^14 + 1.5) / 2^16", 0.25f + 1.5f * STEP },
    { "(2^15 - 0.25) / 2^16", 0.5f - 0.25f * STEP },
    { "(2^15 + 0.75) / 2^16", 0.5f + 0.75f * STEP },
    { "1 - 0.25 / 2^16", 1.0f - 0.25f * STEP },
    { "1 - 0.75 / 2^16", 1.0f - 0.75f * STEP },
    { "1 - 1.25 / 2^16", 1.0f - 1.25f * STEP },
    { "1/3", 1.0f / 3.0f },
    { "0.1", 0.1f },
    { "0x5555 / (2^16 - 1) + 0.25 / 2^16", 21845.0f / M + 0.25f * STEP },
    { "0xC001 / (2^16 - 1)", 49153.0f / M },
};
#define CASE_COUNT (sizeof(cases) / sizeof(cases[0]))

static const unsigned int loaded[COLUMNS] = { 0x0001, 0x4000, 0x5555, 0x8000, 0xAAAB, 0xC001, 0xFFFE, 0xFFFF };
#define WAY_COUNT 3u

static volatile unsigned int *pixels;
static volatile unsigned short *depths;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

// The depth a load may give for value, by the ways the description lists
static float loaded_depth(unsigned int value, unsigned int way) {
    if (way == 1)
        return (float)value / M;
    return ((float)value + (way == 2 ? 0.5f : 0.0f)) * STEP;
}

// Starts a scene on a black color surface with force load and the depth state. Returns the first error or 0.
static int begin_scene(SceGxmDepthStencilForceLoadMode load, SceGxmDepthFunc func, SceGxmDepthWriteMode write) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    for (unsigned int i = 0; i < PIXELS; i++)
        pixels[i] = BLACK;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                       SIZE, (void *)pixels);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_D16,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, (void *)depths, NULL);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth, 1.0f);
    sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, load);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = render_begin_surface(target, NULL, &color, &depth, SIZE, SIZE);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthFunc(render_context, func);
    sceGxmSetBackDepthFunc(render_context, func);
    sceGxmSetFrontDepthWriteEnable(render_context, write);
    sceGxmSetBackDepthWriteEnable(render_context, write);
    return 0;
}

// Draws the rectangle of a column and row at depth z
static void draw_cell(unsigned int column, unsigned int row, float z) {
    const float x = (float)(column * CELL), y = (float)(row * CELL);
    render_rect(program, x, y, x + CELL, y + CELL, z, GREEN);
}

// The index of the centre pixel of a column and row
static unsigned int cell_centre(unsigned int column, unsigned int row) {
    return (row * CELL + CELL / 2) * SIZE + column * CELL + CELL / 2;
}

static void check_store(void) {
    int error = begin_scene(SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED, SCE_GXM_DEPTH_FUNC_ALWAYS,
                            SCE_GXM_DEPTH_WRITE_ENABLED);
    if (error == 0) {
        for (unsigned int i = 0; i < CASE_COUNT; i++)
            draw_cell(i % COLUMNS, i / COLUMNS, cases[i].z);
        error = render_end_surface();
    }
    PRINT("store: scene", error);
    if (error < 0)
        return;
    for (unsigned int i = 0; i < CASE_COUNT; i++)
        PRINTF(depths[cell_centre(i % COLUMNS, i / COLUMNS)], "store: depth %s", cases[i].name);
}

static void check_load(void) {
    for (unsigned int i = 0; i < PIXELS; i++)
        depths[i] = loaded[i % SIZE / CELL];
    int error = begin_scene(SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED, SCE_GXM_DEPTH_FUNC_EQUAL,
                            SCE_GXM_DEPTH_WRITE_DISABLED);
    if (error == 0) {
        for (unsigned int way = 0; way < WAY_COUNT; way++) {
            for (unsigned int column = 0; column < COLUMNS; column++)
                draw_cell(column, way, loaded_depth(loaded[column], way));
        }
        error = render_end_surface();
    }
    PRINT("load: scene", error);
    if (error < 0)
        return;
    for (unsigned int column = 0; column < COLUMNS; column++) {
        unsigned int passed = 0;
        for (unsigned int way = 0; way < WAY_COUNT; way++)
            passed |= (pixels[cell_centre(column, way)] == GREEN) << way;
        PRINTF(passed, "load: ways that equal 0x%04X", loaded[column]);
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 2 * PIXELS * 4, &error);
    PRINT("allocate the color memory", error);
    depths = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, PIXELS * 2, &error);
    PRINT("allocate the depth memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("make the color program", error);
    if (pixels == NULL || depths == NULL || created < 0 || program == NULL)
        test_exit();
    check_store();
    pixels += PIXELS;
    check_load();
    test_exit();
    return 0;
}
