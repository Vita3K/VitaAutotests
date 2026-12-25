// Checks that memory has the depth and stencil that scenes stored, when later scenes use the same depth stencil
// surface or the same memory in another way. The CPU only reads the memory after the last scene of each case.
//
// The surfaces are linear, 32 by 32 pixels with a stride of 32. Each case uses new USER_RW_UNCACHE memory, filled
// with 0x5A bytes before its first scene. Every scene has force load off and is waited for before the next one
// starts. A scene draws a rectangle over all of the surface, which writes one depth and one stencil, over an
// A8B8G8R8 color surface in other memory. It has force store on unless the case says so. The cases:
// - "stencil of two depths": two DF32_S8 scenes with depth in different memory and stencil in the same, then a
//   scene that samples the depth of the first one as a texture
// - "other stencil": two DF32_S8 scenes with depth in the same memory and stencil in different memory
// - "then no stencil": a DF32_S8 scene, then a DF32 scene with depth in the same memory
// - "then only stencil": a DF32_S8 scene, then an S8 scene with stencil in the same memory
// - "same page": two D16 scenes on surfaces next to each other in 4 KiB of memory, then a third one on the second
//   surface with force store off
// - "no draws": a DF32 scene, then one on the same surface that draws nothing
// - "many surfaces": 80 DF32 scenes, each on its own surface
// The test prints how many depths and stencils in memory have the value that was stored to them last.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 32
#define PIXELS (SIZE * SIZE)
#define PAGE_BYTES 4096
#define MANY 80
#define CASE_PAGES 8
// The other cases, the surfaces of "many surfaces", and the color surface of all scenes
#define PAGES (6 * CASE_PAGES + MANY + 1)
#define WHITE 0xFFFFFFFFu
#define QUARTER 0x3E800000u
#define HALF 0x3F000000u

static volatile unsigned char *memory;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_program, *texture_program;

static int begin_scene(const SceGxmDepthStencilSurface *depth) {
    SceGxmColorSurface color;
    const int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                             SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                             SIZE, SIZE, (void *)(memory + (PAGES - 1) * PAGE_BYTES));
    return error == 0 ? render_begin_surface(target, NULL, &color, depth, SIZE, SIZE) : error;
}

// Runs one scene on the depth stencil surface and waits for it. Returns the first error or 0.
static int run_scene(SceGxmDepthStencilFormat format, volatile void *depth_data, volatile void *stencil_data, int store,
                     int draw, float depth, unsigned int stencil) {
    SceGxmDepthStencilSurface surface;
    int error = sceGxmDepthStencilSurfaceInit(&surface, format, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE,
                                              (void *)depth_data, (void *)stencil_data);
    if (error < 0)
        return error;
    if (store)
        sceGxmDepthStencilSurfaceSetForceStoreMode(&surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = begin_scene(&surface);
    if (error < 0)
        return error;
    if (draw) {
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetFrontStencilRef(render_context, stencil);
        sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                                  SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
        render_rect(color_program, 0, 0, SIZE, SIZE, depth, WHITE);
    }
    return render_end_surface();
}

static int store_df32(volatile void *depth_data, volatile void *stencil_data, float depth, unsigned int stencil) {
    const SceGxmDepthStencilFormat format
        = stencil_data ? SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8 : SCE_GXM_DEPTH_STENCIL_FORMAT_DF32;
    return run_scene(format, depth_data, stencil_data, 1, 1, depth, stencil);
}

static int sample_depth(volatile void *depth_data) {
    SceGxmTexture texture;
    int error
        = sceGxmTextureInitLinear(&texture, (const void *)depth_data, SCE_GXM_TEXTURE_FORMAT_F32_R, SIZE, SIZE, 0);
    if (error == 0)
        error = begin_scene(NULL);
    if (error < 0)
        return error;
    render_textured_rect(texture_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
    return render_end_surface();
}

static int count_words(volatile unsigned char *data, unsigned int value) {
    int count = 0;
    for (int i = 0; i < PIXELS; i++)
        count += ((volatile unsigned int *)data)[i] == value;
    return count;
}

static int count_halves(volatile unsigned char *data, unsigned int value) {
    int count = 0;
    for (int i = 0; i < PIXELS; i++)
        count += ((volatile unsigned short *)data)[i] == value;
    return count;
}

static int count_bytes(volatile unsigned char *data, unsigned int value) {
    int count = 0;
    for (int i = 0; i < PIXELS; i++)
        count += data[i] == value;
    return count;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, PAGES * PAGE_BYTES, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    // A F32 texture has one component, and the shader takes four
    static const SceGxmBlendInfo red_only
        = { SCE_GXM_COLOR_MASK_R,      SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FACTOR_ONE,
            SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO };
    color_program = render_color_program(NULL);
    texture_program = render_texture_program_output(&red_only, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the programs", color_program == NULL || texture_program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || color_program == NULL || texture_program == NULL)
        test_exit();
    for (int i = 0; i < PAGES * PAGE_BYTES / 4; i++)
        ((volatile unsigned int *)memory)[i] = 0x5A5A5A5A;

    // The surfaces of the case, each at the start of a page
    volatile unsigned char *first = memory, *second = first + 2 * PAGE_BYTES;
    volatile unsigned char *stencil = first + 4 * PAGE_BYTES, *other_stencil = first + 6 * PAGE_BYTES;

    error = store_df32(first, stencil, 0.25f, 0x21);
    if (error == 0)
        error = store_df32(second, stencil, 0.5f, 0x42);
    if (error == 0)
        error = sample_depth(first);
    PRINT("stencil of two depths: scenes", error);
    PRINT("stencil of two depths: stencils of the second scene", count_bytes(stencil, 0x42));
    PRINT("stencil of two depths: depths of the first scene", count_words(first, QUARTER));
    PRINT("stencil of two depths: depths of the second scene", count_words(second, HALF));

    first += CASE_PAGES * PAGE_BYTES;
    stencil += CASE_PAGES * PAGE_BYTES;
    other_stencil += CASE_PAGES * PAGE_BYTES;
    error = store_df32(first, stencil, 0.25f, 0x21);
    if (error == 0)
        error = store_df32(first, other_stencil, 0.5f, 0x42);
    PRINT("other stencil: scenes", error);
    PRINT("other stencil: stencils of the first scene", count_bytes(stencil, 0x21));
    PRINT("other stencil: stencils of the second scene", count_bytes(other_stencil, 0x42));
    PRINT("other stencil: depths of the second scene", count_words(first, HALF));

    first += CASE_PAGES * PAGE_BYTES;
    stencil += CASE_PAGES * PAGE_BYTES;
    error = store_df32(first, stencil, 0.25f, 0x21);
    if (error == 0)
        error = store_df32(first, NULL, 0.5f, 0);
    PRINT("then no stencil: scenes", error);
    PRINT("then no stencil: stencils of the first scene", count_bytes(stencil, 0x21));
    PRINT("then no stencil: depths of the second scene", count_words(first, HALF));

    first += CASE_PAGES * PAGE_BYTES;
    stencil += CASE_PAGES * PAGE_BYTES;
    error = store_df32(first, stencil, 0.25f, 0x21);
    if (error == 0)
        error = run_scene(SCE_GXM_DEPTH_STENCIL_FORMAT_S8, NULL, stencil, 1, 1, 0.5f, 0x42);
    PRINT("then only stencil: scenes", error);
    PRINT("then only stencil: depths of the first scene", count_words(first, QUARTER));
    PRINT("then only stencil: stencils of the second scene", count_bytes(stencil, 0x42));

    first += CASE_PAGES * PAGE_BYTES;
    second = first + PIXELS * 2;
    error = run_scene(SCE_GXM_DEPTH_STENCIL_FORMAT_D16, first, NULL, 1, 1, 0.25f, 0);
    if (error == 0)
        error = run_scene(SCE_GXM_DEPTH_STENCIL_FORMAT_D16, second, NULL, 1, 1, 0.5f, 0);
    if (error == 0)
        error = run_scene(SCE_GXM_DEPTH_STENCIL_FORMAT_D16, second, NULL, 0, 1, 0.75f, 0);
    PRINT("same page: scenes", error);
    PRINT("same page: depths of the first scene", count_halves(first, 0x4000));
    PRINT("same page: depths of the second scene", count_halves(second, 0x8000));

    first += CASE_PAGES * PAGE_BYTES;
    error = store_df32(first, NULL, 0.25f, 0);
    if (error == 0)
        error = run_scene(SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, first, NULL, 1, 0, 0, 0);
    PRINT("no draws: scenes", error);
    PRINT("no draws: depths of the first scene", count_words(first, QUARTER));

    first += CASE_PAGES * PAGE_BYTES;
    error = 0;
    for (int i = 0; i < MANY && error == 0; i++)
        error = store_df32(first + i * PAGE_BYTES, NULL, (i + 1) / 128.0f, 0);
    PRINT("many surfaces: scenes", error);
    int stored = 0;
    for (int i = 0; i < MANY; i++) {
        const union {
            float value;
            unsigned int bits;
        } depth = { (i + 1) / 128.0f };
        stored += count_words(first + i * PAGE_BYTES, depth.bits) == PIXELS;
    }
    PRINT("many surfaces: surfaces with all the depths of their scene", stored);
    test_exit();
    return 0;
}
