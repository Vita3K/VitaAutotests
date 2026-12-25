// Checks which depth or stencil a scene with force load starts with, when the scene before stored it to the same
// address with another stride or layout.
// All surfaces have 4096 samples, in USER_RW_UNCACHE memory that is new for each case, and every scene has force store
// on. The first scene fills its surface with blocks of 8 by 8 samples that have a value each. The second scene has
// force load on and only draws one block of 16 by 16 samples at (8, 8) of its own surface, so all other samples keep
// what the first scene left in their memory. Some cases then draw such a block at (8, 40) of the first surface again,
// also with force load on. Each scene is waited for, and nothing reads the memory before the last one is done.
// Value v is a depth of about v / 255, or a stencil of v. The CPU counts the samples that have the value of the last
// scene that drew to their place in memory, and how many of those are from the first scene. The values are 3 or more
// apart, and a depth can be 1 / 1024 away.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SAMPLES 4096
#define BLOCK 8
#define PART 16
#define TILE 32
#define MAX_SCENES 3
#define SECOND_VALUE 200
#define THIRD_VALUE 210
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
// The depth or stencil, and the color surface of the scenes
#define CASE_BYTES (2 * SAMPLES * 4)

typedef struct depth_format {
    const char *name;
    SceGxmDepthStencilFormat format;
} depth_format;

static const depth_format formats[] = {
    { "D16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16 },
    { "DF32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32 },
    { "S8", SCE_GXM_DEPTH_STENCIL_FORMAT_S8 },
};

typedef struct geometry {
    int tiled, width, height;
} geometry;

typedef enum { LINEAR_64, LINEAR_128, LINEAR_32, TILED_64, TILED_32, GEOMETRIES } geometry_index;

// The stride is the width
static const geometry geometries[GEOMETRIES] = {
    [LINEAR_64] = { 0, 64, 64 },
    [LINEAR_128] = { 0, 128, 32 },
    [LINEAR_32] = { 0, 32, 128 },
    [TILED_64] = { 1, 64, 64 },
    [TILED_32] = { 1, 32, 128 },
};

typedef struct stride_case {
    const char *name;
    int scenes;
    geometry_index surfaces[MAX_SCENES];
} stride_case;

static const stride_case cases[] = {
    { "same stride", 2, { LINEAR_64, LINEAR_64 } },
    { "twice the stride", 2, { LINEAR_64, LINEAR_128 } },
    { "half the stride", 2, { LINEAR_64, LINEAR_32 } },
    { "linear, then tiled", 2, { LINEAR_64, TILED_64 } },
    { "tiled, then linear", 2, { TILED_64, LINEAR_64 } },
    { "tiled, half the width", 2, { TILED_64, TILED_32 } },
    { "twice the stride and back", 3, { LINEAR_64, LINEAR_128, LINEAR_64 } },
    { "half the stride and back", 3, { LINEAR_64, LINEAR_32, LINEAR_64 } },
    { "tiled and back", 3, { LINEAR_64, TILED_64, LINEAR_64 } },
};

static SceGxmRenderTarget *targets[GEOMETRIES];
static SceGxmFragmentProgram *program;
static unsigned char expected[SAMPLES];

// The place in memory of sample (x, y), in samples
static int find_place(const geometry *surface, int x, int y) {
    if (surface->tiled)
        return (y / TILE * (surface->width / TILE) + x / TILE) * TILE * TILE + y % TILE * TILE + x % TILE;
    return y * surface->width + x;
}

static void draw_block(const geometry *surface, int x, int y, int size, unsigned int value) {
    sceGxmSetFrontStencilRef(render_context, value);
    render_rect(program, x, y, x + size, y + size, value / 255.0f, 0xFFFFFFFF);
    for (int row = y; row < y + size; row++)
        for (int column = x; column < x + size; column++)
            expected[find_place(surface, column, row)] = value;
}

static int run_scene(const depth_format *format, geometry_index index, int scene, volatile unsigned char *memory) {
    const geometry *surface = &geometries[index];
    const int stencil = format->format == SCE_GXM_DEPTH_STENCIL_FORMAT_S8;
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                       surface->width, surface->height, surface->width,
                                       (void *)(memory + SAMPLES * 4));
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(
            &depth, format->format,
            surface->tiled ? SCE_GXM_DEPTH_STENCIL_SURFACE_TILED : SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, surface->width,
            stencil ? NULL : (void *)memory, stencil ? (void *)memory : NULL);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    if (scene > 0)
        sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    error = render_begin_surface(targets[index], NULL, &color, &depth, surface->width, surface->height);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                              SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    if (scene > 0) {
        draw_block(surface, 8, scene == 1 ? 8 : 40, PART, scene == 1 ? SECOND_VALUE : THIRD_VALUE);
    } else {
        for (int y = 0; y < surface->height; y += BLOCK)
            for (int x = 0; x < surface->width; x += BLOCK)
                draw_block(surface, x, y, BLOCK, 3 * (y / BLOCK * (surface->width / BLOCK) + x / BLOCK) + 2);
    }
    return render_end_surface();
}

static int is_right(const depth_format *format, const volatile unsigned char *memory, int place) {
    if (format->format == SCE_GXM_DEPTH_STENCIL_FORMAT_S8)
        return memory[place] == expected[place];
    const float depth = format->format == SCE_GXM_DEPTH_STENCIL_FORMAT_D16
        ? ((const volatile unsigned short *)memory)[place] / 65535.0f
        : ((const volatile float *)memory)[place];
    const float difference = depth - expected[place] / 255.0f;
    return difference > -1.0f / 1024.0f && difference < 1.0f / 1024.0f;
}

static void run_case(const depth_format *format, const stride_case *test, volatile unsigned char *memory) {
    int error = 0;
    for (int i = 0; i < test->scenes && error == 0; i++)
        error = run_scene(format, test->surfaces[i], i, memory);
    PRINTF(error, "%s, %s: scenes", format->name, test->name);
    if (error < 0)
        return;
    int right = 0, first = 0;
    for (int i = 0; i < SAMPLES; i++) {
        if (!is_right(format, memory, i))
            continue;
        right++;
        first += expected[i] < SECOND_VALUE;
    }
    PRINTF(right, "%s, %s: right samples", format->name, test->name);
    PRINTF(first, "%s, %s: right samples of the first scene", format->name, test->name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    for (int i = 0; i < GEOMETRIES && error == 0; i++)
        error = render_create_target(geometries[i].width, geometries[i].height, &targets[i]);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    program = render_color_program(NULL);
    PRINT("create the program", program == NULL ? -1 : 0);
    volatile unsigned char *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                           COUNT(formats) * COUNT(cases) * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (program == NULL || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(formats); i++)
        for (unsigned int j = 0; j < COUNT(cases); j++)
            run_case(&formats[i], &cases[j], memory + (i * COUNT(cases) + j) * CASE_BYTES);
    test_exit();
    return 0;
}
