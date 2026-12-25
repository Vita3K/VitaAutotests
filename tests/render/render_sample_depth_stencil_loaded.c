// Checks that a texture samples the depth of a DF32_S8 surface when a scene loads only the stencil of that surface.
//
// Every surface is linear, 64 by 64 with a stride of 64, in USER_RW_UNCACHE memory. The color surfaces are A8B8G8R8
// and start as zeros. For each case:
// - a scene with force store on fills a DF32_S8 surface with a depth of about 0.25, the background depth, and draws
//   stencil 0x11 over it with depth writes off
// - the CPU writes stencil 0x22 over the stencil memory
// - a scene with an S8 surface on the same stencil memory, with force load on and force store off, draws a green
//   rectangle over the color surface where the stencil is 0x22
// The depth is sampled as an F32_R texture, 1:1 with point filtering, and written as red:
// - "by the next scene": by a scene without a depth stencil surface, to a second color surface
// - "by the same scene": by the scene that loads the stencil, over the green rectangle. It keeps the green.
//
// The depth is 0x3E800040 as a word. Its lowest byte and its value times 255 are both 64, so it doesn't matter how the
// shader gets a float. The test prints how many pixels are green, and how many have the depth as red, at most 1 away.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define BLOCK_BYTES (SIZE * SIZE * 4)
// The first color surface, the output, the depth and the stencil of a case
#define CASE_BYTES (4 * BLOCK_BYTES)
#define OLD_STENCIL 0x11
#define NEW_STENCIL 0x22
#define GREEN 0xFF00FF00u
#define DEPTH_WORD 0x3E800040u
#define DEPTH_RED (DEPTH_WORD & 0xFF)

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_program, *red_program;

static int init_color(SceGxmColorSurface *surface, volatile unsigned int *pixels) {
    for (int i = 0; i < SIZE * SIZE; i++)
        pixels[i] = 0;
    return sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                  SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                  SIZE, (void *)pixels);
}

static void set_stencil(unsigned int ref, SceGxmStencilFunc func, SceGxmStencilOp op) {
    sceGxmSetFrontStencilRef(render_context, ref);
    sceGxmSetFrontStencilFunc(render_context, func, op, op, op, 0xFF, 0xFF);
}

static void run_case(const char *name, int same_scene, volatile unsigned char *memory) {
    volatile unsigned int *pixels = (volatile unsigned int *)memory;
    volatile unsigned int *output_pixels = pixels + SIZE * SIZE;
    volatile unsigned char *depth_memory = memory + 2 * BLOCK_BYTES;
    volatile unsigned char *stencil_memory = memory + 3 * BLOCK_BYTES;
    SceGxmColorSurface color, output;
    SceGxmDepthStencilSurface both, stencil;
    SceGxmTexture texture;
    int error = init_color(&color, pixels);
    if (error == 0)
        error = init_color(&output, output_pixels);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&both, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, (void *)depth_memory,
                                              (void *)stencil_memory);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&stencil, SCE_GXM_DEPTH_STENCIL_FORMAT_S8,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, NULL, (void *)stencil_memory);
    if (error == 0)
        error = sceGxmTextureInitLinear(&texture, (const void *)depth_memory, SCE_GXM_TEXTURE_FORMAT_F32_R, SIZE, SIZE,
                                        0);
    PRINTF(error, "%s: surfaces and texture", name);
    if (error < 0)
        return;
    sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    const union {
        unsigned int word;
        float value;
    } depth = { DEPTH_WORD };
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&both, depth.value);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&both, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    sceGxmDepthStencilSurfaceSetForceLoadMode(&stencil, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);

    error = render_begin_surface(target, NULL, &color, &both, SIZE, SIZE);
    if (error == 0) {
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        set_stencil(OLD_STENCIL, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE);
        render_rect(color_program, 0, 0, SIZE, SIZE, 0.5f, 0);
        error = render_end_surface();
    }
    for (int i = 0; i < SIZE * SIZE; i++)
        stencil_memory[i] = NEW_STENCIL;

    if (error == 0)
        error = render_begin_surface(target, NULL, &color, &stencil, SIZE, SIZE);
    if (error == 0) {
        sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
        set_stencil(NEW_STENCIL, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP);
        render_rect(color_program, 0, 0, SIZE, SIZE, 0.5f, GREEN);
        if (same_scene) {
            set_stencil(0, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP);
            render_textured_rect(red_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
        }
        error = render_end_surface();
    }
    if (!same_scene) {
        if (error == 0)
            error = render_begin_surface(target, NULL, &output, NULL, SIZE, SIZE);
        if (error == 0) {
            render_textured_rect(red_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
            error = render_end_surface();
        }
    }
    PRINTF(error, "%s: scenes", name);

    const volatile unsigned int *red_pixels = same_scene ? pixels : output_pixels;
    int green = 0, red = 0;
    for (int i = 0; i < SIZE * SIZE; i++) {
        green += (pixels[i] & 0xFFFFFF00) == GREEN;
        red += (red_pixels[i] & 0xFF) >= DEPTH_RED - 1 && (red_pixels[i] & 0xFF) <= DEPTH_RED + 1;
    }
    PRINTF(green, "%s: pixels with the stencil of the CPU", name);
    PRINTF(red, "%s: pixels with the depth", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned char *memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 2 * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    // The texture has one component, and the shader takes four
    static const SceGxmBlendInfo red_only
        = { SCE_GXM_COLOR_MASK_R,      SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FACTOR_ONE,
            SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO };
    color_program = render_color_program(NULL);
    red_program = render_texture_program_output(&red_only, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the programs", color_program == NULL || red_program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || color_program == NULL || red_program == NULL)
        test_exit();

    run_case("by the next scene", 0, memory);
    run_case("by the same scene", 1, memory + CASE_BYTES);
    test_exit();
    return 0;
}
