// Checks which depth a scene stores when it draws at depths below 0, from 0 to 1, and past 1, and that the next scene
// loads the same. The z of the draws is always from -w to w, so neither the near nor the far plane cuts them. The z
// scale of the viewport is 4.
// The surfaces are 128 by 64 samples with a stride of 128, linear, in USER_RW_UNCACHE memory that is new for each
// format. The first scene has force store on and draws a tile of 32 by 32 samples at each depth, with depth writes on
// and the depth test always passing. The second scene has force load on and force store off. It draws each tile again
// at the same depth in green over an A8B8G8R8 surface filled with zeros, with the depth test equal, so a tile is green
// if the depth it loads is the one that a draw at this depth has. Nothing reads the memory before that scene is done.
// Then the CPU prints the stored depth of each tile in 1 / 256, rounded to the closest, if all samples of it have the
// same one, and how many of its pixels are green.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 128
#define HEIGHT 64
#define SAMPLES (WIDTH * HEIGHT)
#define TILE 32
#define TILES 8
#define Z_SCALE 4.0f
// The depth and the color surfaces of both scenes
#define CASE_BYTES (3 * SAMPLES * 4)
#define GREEN 0xFF00FF00u
#define NOT_THE_SAME 0x7FFFFFFF
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static const struct {
    const char *name;
    SceGxmDepthStencilFormat format;
} formats[] = {
    { "D16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16 },
    { "S8D24", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24 },
    { "DF32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32 },
};

// All formats keep the ones from 0 to 1 as they are
static const struct {
    const char *name;
    float depth;
} depths[TILES] = {
    { "-3", -3.0f },     { "-0.5", -0.5f }, { "0", 0.0f },     { "0.25", 0.25f },
    { "0.75", 0.75f },   { "1", 1.0f },     { "1.5", 1.5f },   { "3", 3.0f },
};

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

static int run_scene(SceGxmDepthStencilFormat format, int load, volatile unsigned int *memory) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH,
                                       HEIGHT, WIDTH, (void *)(memory + (load ? 2 : 1) * SAMPLES));
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&depth, format, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, WIDTH,
                                              (void *)memory, NULL);
    if (error < 0)
        return error;
    if (load)
        sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    else
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = render_begin_surface(target, NULL, &color, &depth, WIDTH, HEIGHT);
    if (error < 0)
        return error;
    sceGxmSetViewport(render_context, WIDTH / 2.0f, WIDTH / 2.0f, HEIGHT / 2.0f, -(HEIGHT / 2.0f), 0.0f, Z_SCALE);
    sceGxmSetFrontDepthWriteEnable(render_context,
                                   load ? SCE_GXM_DEPTH_WRITE_DISABLED : SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, load ? SCE_GXM_DEPTH_FUNC_EQUAL : SCE_GXM_DEPTH_FUNC_ALWAYS);
    for (int i = 0; i < TILES; i++) {
        const int x = i * TILE % WIDTH, y = i * TILE / WIDTH * TILE;
        render_rect(program, x, y, x + TILE, y + TILE, depths[i].depth / Z_SCALE, GREEN);
    }
    return render_end_surface();
}

static float read_depth(SceGxmDepthStencilFormat format, const volatile void *memory, int i) {
    if (format == SCE_GXM_DEPTH_STENCIL_FORMAT_D16)
        return ((const volatile unsigned short *)memory)[i] / 65536.0f;
    if (format == SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24)
        return (((const volatile unsigned int *)memory)[i] & 0xFFFFFF) / 16777216.0f;
    return ((const volatile float *)memory)[i];
}

static int round_depth(float depth) {
    return (int)(depth * 256.0f + (depth < 0.0f ? -0.5f : 0.5f));
}

static void run_case(int index, volatile unsigned int *memory) {
    const SceGxmDepthStencilFormat format = formats[index].format;
    for (int i = 0; i < SAMPLES; i++)
        memory[2 * SAMPLES + i] = 0;
    int error = run_scene(format, 0, memory);
    if (error == 0)
        error = run_scene(format, 1, memory);
    PRINTF(error, "%s: scenes", formats[index].name);
    if (error < 0)
        return;
    for (int tile = 0; tile < TILES; tile++) {
        const int first = tile * TILE / WIDTH * TILE * WIDTH + tile * TILE % WIDTH;
        int stored = round_depth(read_depth(format, memory, first)), green = 0;
        for (int y = 0; y < TILE; y++) {
            for (int x = 0; x < TILE; x++) {
                const int i = first + y * WIDTH + x;
                if (round_depth(read_depth(format, memory, i)) != stored)
                    stored = NOT_THE_SAME;
                green += memory[2 * SAMPLES + i] == GREEN;
            }
        }
        PRINTF(stored, "%s, depth %s: stored", formats[index].name, depths[tile].name);
        PRINTF(green, "%s, depth %s: green pixels", formats[index].name, depths[tile].name);
    }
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
                                                          COUNT(formats) * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (program == NULL || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(formats); i++)
        run_case(i, memory + i * CASE_BYTES / 4);
    test_exit();
    return 0;
}
