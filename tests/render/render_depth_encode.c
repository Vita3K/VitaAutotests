// Checks which 24 bit value a depth is stored as in an S8D24 surface. The color surface is a linear
// A8B8G8R8 surface of 64 by 64 pixels and the depth stencil surface a linear S8D24 surface of 64 by
// 64 samples with no stencil data, each at the base of its own 64 KiB USER_RW_UNCACHE block, with
// force load disabled, force store enabled, a background depth of 1 and a background stencil of 0.
// One scene with no clear, the depth test ALWAYS and depth writes on draws:
// - flat rectangles of 8 by 8 pixels, 8 to a row from (0, 0), one for each depth in the list below.
//   The depths are float values picked so that the stored values tell apart a scale of 2^24 or
//   2^24 - 1 and rounding to nearest, half up or down.
// - 4 strips of 64 by 8 pixels from y 32, each a plane whose depth rises from its base at x 0 by a
//   number of steps of 2^-24 at x 64: base 0.25 rising 16, base 0.5 rising 16, base 0.75 rising 16,
//   and base 0.25 rising 64.
// The test prints the depth word at the centre pixel (4, 4) of each rectangle, and for each strip
// the depth words of its row 4, as the difference to the word at x 0 and that word.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define BLOCK_SIZE (64 * 1024)
#define BLOCK_WORDS (BLOCK_SIZE / 4)
#define FILL_WORD 0x5A5A5A5Au
#define GREEN 0xFF00FF00u
#define CELL 8
#define STEP (1.0f / 16777216.0f)
#define M 16777215.0f

typedef struct depth_case {
    const char *name;
    float z;
} depth_case;

// The values are written so the compiler rounds each one to float once
static const depth_case flat_cases[] = {
    { "0", 0.0f },
    { "0.25", 0.25f },
    { "0.5", 0.5f },
    { "0.75", 0.75f },
    { "1", 1.0f },
    { "1 - 2^-24", 1.0f - STEP },
    { "1 - 2^-23", 1.0f - 2 * STEP },
    { "0.75 - 2^-24", 0.75f - STEP },
    { "1/3", 1.0f / 3.0f },
    { "0.1", 0.1f },
    { "(2^22 + 0.5) / 2^24", 0.25f + 0.5f * STEP },
    { "(2^22 + 1.5) / 2^24", 0.25f + 1.5f * STEP },
    { "(2^22 + 0.75) / 2^24", 0.25f + 0.75f * STEP },
    { "(2^23 - 0.5) / 2^24", 0.5f - 0.5f * STEP },
    { "(2^23 + 1) / (2^24 - 1)", 8388609.0f / M },
    { "(3 * 2^22 + 1) / (2^24 - 1)", 12582913.0f / M },
    { "-0.25", -0.25f },
    { "1.25", 1.25f },
};

typedef struct strip_case {
    float base;
    int rise;
} strip_case;

static const strip_case strips[] = { { 0.25f, 16 }, { 0.5f, 16 }, { 0.75f, 16 }, { 0.25f, 64 } };

static unsigned int *color_mem;
static unsigned int *depth_mem;
static SceGxmColorSurface color_surface;
static SceGxmDepthStencilSurface depth_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

static void fill_words(unsigned int *mem, int count, unsigned int value) {
    volatile unsigned int *words = mem;
    for (int i = 0; i < count; i++)
        words[i] = value;
}

static void print_line(const char *line, int len, int size) {
    test_output(line, len < size ? len : size - 1);
}

static void setup(void) {
    int error = 0;
    color_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the color memory", error);
    depth_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the depth memory", error);
    if (color_mem == NULL || depth_mem == NULL)
        test_exit();
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    program = render_color_program(NULL);
    PRINT("create the color program", program == NULL ? -1 : 0);
    if (created < 0 || program == NULL)
        test_exit();
}

static int setup_surfaces(void) {
    const int color = sceGxmColorSurfaceInit(&color_surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                                             SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                             SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE, color_mem);
    if (color < 0)
        return color;
    const int depth = sceGxmDepthStencilSurfaceInit(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                                    SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, depth_mem, NULL);
    if (depth < 0)
        return depth;
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth_surface, 1.0f);
    sceGxmDepthStencilSurfaceSetBackgroundStencil(&depth_surface, 0);
    sceGxmDepthStencilSurfaceSetForceLoadMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    return 0;
}

static void depth_writes_on(void) {
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
}

static void draw(void) {
    const int flats = sizeof(flat_cases) / sizeof(flat_cases[0]);
    for (int i = 0; i < flats; i++) {
        const float x = (float)((i % 8) * CELL), y = (float)((i / 8) * CELL);
        render_rect(program, x, y, x + CELL, y + CELL, flat_cases[i].z, GREEN);
    }
    for (int s = 0; s < 4; s++) {
        const float y = (float)(32 + s * CELL), z0 = strips[s].base, z1 = strips[s].base + strips[s].rise * STEP;
        const render_color_vertex v[4] = {
            { 0.0f, y, z0, GREEN }, { (float)SIZE, y, z1, GREEN }, { 0.0f, y + CELL, z0, GREEN }, { (float)SIZE, y + CELL, z1, GREEN }
        };
        render_colored(program, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, v, 4);
    }
}

static void report(void) {
    const volatile unsigned int *words = depth_mem;
    const int flats = sizeof(flat_cases) / sizeof(flat_cases[0]);
    for (int i = 0; i < flats; i++) {
        const unsigned int x = (i % 8) * CELL + CELL / 2, y = (i / 8) * CELL + CELL / 2;
        PRINTF(words[y * SIZE + x], "depth %s", flat_cases[i].name);
    }
    for (int s = 0; s < 4; s++) {
        const unsigned int y = 32 + s * CELL + CELL / 2;
        const unsigned int first = words[y * SIZE];
        char line[160];
        int len = sceClibSnprintf(line, sizeof(line), "strip base %s rising %d: word at x 0: 0x%08X\n",
                                  s == 1 ? "0.5" : s == 2 ? "0.75" : "0.25", strips[s].rise, first);
        print_line(line, len, sizeof(line));
        for (int x0 = 0; x0 < SIZE; x0 += 16) {
            len = sceClibSnprintf(line, sizeof(line), "strip base %s rising %d: x %2d to %2d:",
                                  s == 1 ? "0.5" : s == 2 ? "0.75" : "0.25", strips[s].rise, x0, x0 + 15);
            for (int x = x0; x < x0 + 16 && len < (int)sizeof(line) - 8; x++)
                len += sceClibSnprintf(line + len, sizeof(line) - len, " %d", (int)(words[y * SIZE + x] - first));
            if (len < (int)sizeof(line) - 1) {
                line[len++] = '\n';
                line[len] = '\0';
            }
            print_line(line, len, sizeof(line));
        }
    }
    int past = 0;
    for (int i = SIZE * SIZE; i < BLOCK_WORDS; i++)
        past += words[i] != FILL_WORD;
    PRINTF(past, "changed depth words past the surface");
}

int main(void) {
    const int init = render_init();
    PRINT("set up rendering", init);
    if (init < 0)
        test_exit();
    setup();
    fill_words(color_mem, BLOCK_WORDS, FILL_WORD);
    fill_words(depth_mem, BLOCK_WORDS, FILL_WORD);
    const int surfaces = setup_surfaces();
    PRINT("set up the surfaces", surfaces);
    if (surfaces < 0)
        test_exit();
    const int begin = render_begin_surface(target, NULL, &color_surface, &depth_surface, SIZE, SIZE);
    if (begin >= 0) {
        depth_writes_on();
        draw();
    }
    const int result = render_end_surface();
    PRINT("begin scene", begin);
    PRINT("render", result);
    if (begin >= 0)
        report();
    test_exit();
    return 0;
}
