// Checks the depth and stencil that a scene stores to a surface when it loads them from a surface with another format.
// All surfaces are linear, 64 by 64 samples with a stride of 64, in USER_RW_UNCACHE memory that is new for each case.
// The CPU fills the surface to load with depth 0.25 and stencil 0x11, the ones its format has. That one has force load
// on, a background depth of 0.875 and a background stencil of 0x33. The surface to store has force store on. The scene
// draws depth 0.75 with stencil 0x22 over the left half, with tests that always pass, and is waited for. So the right
// half gets what was loaded, or the background where the format to load has no depth or no stencil.
// The pairs of formats are the ones that sceGxmBeginSceneEx takes. The surface to store has all parts of the other one.
// The CPU counts the samples of each half that have the right depth and the right stencil. A depth can be 1 / 1024
// away. Formats without one of them don't print it.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define HALF (SIZE / 2)
#define SAMPLES (SIZE * SIZE)
#define BLOCK_BYTES (SAMPLES * 4)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

enum { LOADED_DEPTH, LOADED_STENCIL, STORED_DEPTH, STORED_STENCIL, COLOR, BLOCKS };

static const struct {
    const char *name;
    SceGxmDepthStencilFormat format;
    int has_depth;
    // In memory of its own
    int has_stencil;
} formats[] = {
    { "D16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16, 1, 0 },
    { "DF32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, 1, 0 },
    { "S8", SCE_GXM_DEPTH_STENCIL_FORMAT_S8, 0, 1 },
    { "S8D24", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, 1, 0 },
    { "DF32_S8", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8, 1, 1 },
};

typedef enum { D16, DF32, S8, S8D24, DF32_S8 } format_index;

static const struct {
    format_index loaded, stored;
} pairs[] = {
    { D16, DF32 },   { D16, S8D24 },   { D16, DF32_S8 }, { DF32, D16 },      { DF32, S8D24 },
    { DF32, DF32_S8 }, { S8, S8D24 }, { S8, DF32_S8 },  { S8D24, DF32_S8 }, { DF32_S8, S8D24 },
};

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

static int init_surface(SceGxmDepthStencilSurface *surface, format_index format, volatile unsigned char *depth,
                        volatile unsigned char *stencil) {
    return sceGxmDepthStencilSurfaceInit(surface, formats[format].format, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE,
                                         formats[format].has_depth ? (void *)depth : NULL,
                                         formats[format].has_stencil ? (void *)stencil : NULL);
}

static void fill_surface(format_index format, volatile unsigned char *depth, volatile unsigned char *stencil) {
    for (int i = 0; i < SAMPLES; i++) {
        if (format == D16)
            ((volatile unsigned short *)depth)[i] = 0x4000;
        else if (format == S8D24)
            ((volatile unsigned int *)depth)[i] = 0x11400000;
        else if (formats[format].has_depth)
            ((volatile float *)depth)[i] = 0.25f;
        if (formats[format].has_stencil)
            stencil[i] = 0x11;
    }
}

static float read_depth(format_index format, const volatile unsigned char *depth, int i) {
    if (format == D16)
        return ((const volatile unsigned short *)depth)[i] / 65535.0f;
    if (format == S8D24)
        return (((const volatile unsigned int *)depth)[i] & 0xFFFFFF) / 16777215.0f;
    return ((const volatile float *)depth)[i];
}

static int run_scene(format_index loaded, format_index stored, volatile unsigned char *memory) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface load, store;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                       SIZE, (void *)(memory + COLOR * BLOCK_BYTES));
    if (error == 0)
        error = init_surface(&load, loaded, memory + LOADED_DEPTH * BLOCK_BYTES, memory + LOADED_STENCIL * BLOCK_BYTES);
    if (error == 0)
        error = init_surface(&store, stored, memory + STORED_DEPTH * BLOCK_BYTES,
                             memory + STORED_STENCIL * BLOCK_BYTES);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceLoadMode(&load, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&load, 0.875f);
    sceGxmDepthStencilSurfaceSetBackgroundStencil(&load, 0x33);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&store, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = render_begin_surface_load(target, NULL, &color, &load, &store, SIZE, SIZE);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontStencilRef(render_context, 0x22);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                              SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    render_rect(program, 0, 0, HALF, SIZE, 0.75f, 0xFFFFFFFF);
    return render_end_surface();
}

static void run_case(format_index loaded, format_index stored, volatile unsigned char *memory) {
    const char *from = formats[loaded].name, *to = formats[stored].name;
    fill_surface(loaded, memory + LOADED_DEPTH * BLOCK_BYTES, memory + LOADED_STENCIL * BLOCK_BYTES);
    const int error = run_scene(loaded, stored, memory);
    PRINTF(error, "%s to %s: scene", from, to);
    if (error < 0)
        return;
    const volatile unsigned char *depths = memory + STORED_DEPTH * BLOCK_BYTES;
    const volatile unsigned char *stencils = memory + STORED_STENCIL * BLOCK_BYTES;
    const float depth[2] = { 0.75f, formats[loaded].has_depth ? 0.25f : 0.875f };
    const unsigned int stencil[2] = { 0x22, formats[loaded].has_stencil || loaded == S8D24 ? 0x11 : 0x33 };
    int right_depths[2] = { 0, 0 }, right_stencils[2] = { 0, 0 };
    for (int i = 0; i < SAMPLES; i++) {
        const int half = i % SIZE / HALF;
        if (formats[stored].has_depth) {
            const float difference = read_depth(stored, depths, i) - depth[half];
            right_depths[half] += difference > -1.0f / 1024.0f && difference < 1.0f / 1024.0f;
        }
        const unsigned int value = stored == S8D24 ? ((const volatile unsigned int *)depths)[i] >> 24 : stencils[i];
        right_stencils[half] += value == stencil[half];
    }
    for (int half = 0; half < 2; half++) {
        const char *side = half == 0 ? "left" : "right";
        if (formats[stored].has_depth)
            PRINTF(right_depths[half], "%s to %s: right depths in the %s half", from, to, side);
        if (formats[stored].has_stencil || stored == S8D24)
            PRINTF(right_stencils[half], "%s to %s: right stencils in the %s half", from, to, side);
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", error);
    program = render_color_program(NULL);
    PRINT("create the program", program == NULL ? -1 : 0);
    volatile unsigned char *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, COUNT(pairs) * BLOCKS * BLOCK_BYTES, &error);
    PRINT("allocate the memory", error);
    if (target == NULL || program == NULL || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(pairs); i++)
        run_case(pairs[i].loaded, pairs[i].stored, memory + i * BLOCKS * BLOCK_BYTES);
    test_exit();
    return 0;
}
