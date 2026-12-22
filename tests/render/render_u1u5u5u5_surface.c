// Drawing into a U1U5U5U5 color surface and writing it with the CPU, then drawing the surface as a
// texture with alpha blending, as a game does with its UI text.
//
// Each case uses a linear A1R5G5B5 surface: one of 960x544, and one of 32x32 that starts 0x400 bytes
// into a page, so that it doesn't cover any page by itself. A third case is the 32x32 one again, where
// the CPU first writes a word just below the surface, on its page, before it writes the surface, as
// when a game writes other data next to it. Each case goes through four steps, and
// after each one a frame clears the display to blue and draws the surface over all of it as an
// A1R5G5B5 texture, blended by its alpha:
//   0. a scene clears the surface to transparent yellow (alpha 0), then draws an opaque white
//      rectangle over its left third;
//   1. the same with the rectangle over the right third;
//   2. the CPU writes the surface: transparent yellow, with opaque white over the middle third (in the
//      third case, after the word below it);
//   3. a scene clears the surface again and draws the rectangle over the left third.
// After each step the test prints the surface's 16 bit pixel and the display's pixel in the middle of
// each third. The display should show white where the surface has the rectangle, and blue elsewhere.
#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define BLOCK_SIZE 0x140000
#define THIRDS 3
#define STEPS 4
#define TRANSPARENT_YELLOW 0x7FE0
#define OPAQUE_WHITE 0xFFFF

typedef struct surface_case {
    const char *name;
    unsigned int width, height, offset;
    // The CPU writes the word below the surface before it writes the surface
    int write_below;
} surface_case;

static const surface_case cases[] = {
    { "960x544", RENDER_WIDTH, RENDER_HEIGHT, 0, 0 },
    { "32x32 in a page", 32, 32, 0x400, 0 },
    { "32x32 after a write below it", 32, 32, 0x400, 1 },
};

static const char *const third_names[THIRDS] = { "left", "middle", "right" };

static unsigned int display_pixel(int x, int y) {
    SceDisplayFrameBuf fb = { .size = sizeof(fb) };
    if (sceDisplayGetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME) < 0 || fb.base == NULL)
        return 0xDEADBEEF;
    return ((const unsigned int *)fb.base)[y * fb.pitch + x];
}

// Draws a scene into the surface: a clear to transparent yellow, then the white rectangle over a third.
// Positions are in the 960x544 frame, which the viewport maps to the whole surface.
static void draw_scene(SceGxmRenderTarget *target, SceGxmColorSurface *surface, const surface_case *c,
                       SceGxmFragmentProgram *opaque, int third, const char *step) {
    const int result = sceGxmBeginScene(render_context, 0, target, NULL, NULL, NULL, surface, NULL);
    PRINTF(result, "%s: %s: begin the scene", c->name, step);
    if (result != 0)
        return;
    sceGxmSetViewport(render_context, c->width / 2.0f, c->width / 2.0f, c->height / 2.0f, -(c->height / 2.0f), 0.0f,
                      1.0f);
    sceGxmSetCullMode(render_context, SCE_GXM_CULL_NONE);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    // 0xAABBGGRR: yellow with alpha 0, then opaque white
    render_clear(0x0000FFFF);
    render_rect(opaque, third * RENDER_WIDTH / THIRDS, 0, (third + 1) * RENDER_WIDTH / THIRDS, RENDER_HEIGHT, 0.5f,
                0xFFFFFFFF);
    PRINTF(sceGxmEndScene(render_context, NULL, NULL), "%s: %s: end the scene", c->name, step);
    sceGxmFinish(render_context);
}

// The CPU writes the surface: transparent yellow, with opaque white over the middle third
static void write_surface(unsigned short *pixels, const surface_case *c) {
    for (unsigned int y = 0; y < c->height; y++) {
        for (unsigned int x = 0; x < c->width; x++) {
            const unsigned int third = x * THIRDS / c->width;
            pixels[y * c->width + x] = third == 1 ? OPAQUE_WHITE : TRANSPARENT_YELLOW;
        }
    }
}

static void show(const SceGxmTexture *texture, SceGxmFragmentProgram *blended, const unsigned short *pixels,
                 const surface_case *c, const char *step) {
    for (int i = 0; i < THIRDS; i++) {
        const unsigned int x = i * c->width / THIRDS + c->width / THIRDS / 2;
        PRINTF(pixels[(c->height / 2) * c->width + x], "%s: %s: %s: surface pixel", c->name, step, third_names[i]);
    }
    PRINTF(render_begin(), "%s: %s: begin a frame", c->name, step);
    render_clear(0xFFFF0000);
    render_textured_rect(blended, texture, 0, 0, RENDER_WIDTH, RENDER_HEIGHT, 0, 0, 1, 1);
    PRINTF(render_end(), "%s: %s: end the frame", c->name, step);
    for (int i = 0; i < THIRDS; i++) {
        const int x = i * RENDER_WIDTH / THIRDS + RENDER_WIDTH / THIRDS / 2;
        PRINTF(display_pixel(x, RENDER_HEIGHT / 2), "%s: %s: %s: on the display", c->name, step, third_names[i]);
    }
}

static void run_case(const surface_case *c, void *block_base, SceGxmFragmentProgram *opaque,
                     SceGxmFragmentProgram *blended) {
    unsigned short *pixels = (unsigned short *)((char *)block_base + c->offset);
    sceClibMemset(block_base, 0, BLOCK_SIZE);

    SceGxmColorSurface surface;
    PRINTF(sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A1R5G5B5, SCE_GXM_COLOR_SURFACE_LINEAR,
                                  SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, c->width,
                                  c->height, c->width, pixels),
           "%s: set up the surface", c->name);
    SceGxmRenderTarget *target = NULL;
    SceGxmRenderTargetParams target_params = { 0 };
    target_params.width = c->width;
    target_params.height = c->height;
    target_params.scenesPerFrame = 1;
    target_params.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
    target_params.driverMemBlock = -1;
    PRINTF(sceGxmCreateRenderTarget(&target_params, &target), "%s: create the render target", c->name);
    SceGxmTexture texture;
    PRINTF(sceGxmTextureInitLinear(&texture, pixels, SCE_GXM_TEXTURE_FORMAT_A1R5G5B5, c->width, c->height, 0),
           "%s: set up the texture", c->name);

    static const char *const steps[STEPS] = { "step 0, scene", "step 1, scene", "step 2, CPU", "step 3, scene" };
    static const int thirds[STEPS] = { 0, THIRDS - 1, 1, 0 };
    for (int step = 0; step < STEPS; step++) {
        if (step == 2) {
            if (c->write_below)
                ((volatile unsigned int *)pixels)[-1] = 0x12345678;
            write_surface(pixels, c);
        }
        else
            draw_scene(target, &surface, c, opaque, thirds[step], steps[step]);
        show(&texture, blended, pixels, c, steps[step]);
    }

    PRINTF(sceGxmDestroyRenderTarget(target), "%s: destroy the render target", c->name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    const SceUID block = sceKernelAllocMemBlock("a1r5g5b5 surface", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                BLOCK_SIZE, NULL);
    PRINT("allocate the surface", test_created(block));
    void *mem = NULL;
    if (block < 0 || sceKernelGetMemBlockBase(block, &mem) < 0)
        test_exit();
    const int mapped = sceGxmMapMemory(mem, BLOCK_SIZE, SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE);
    PRINT("map the surface", mapped);
    if (mapped < 0)
        test_exit();

    SceGxmFragmentProgram *opaque = render_color_program(NULL);
    const SceGxmBlendInfo alpha_blend = {
        .colorMask = SCE_GXM_COLOR_MASK_ALL,
        .colorFunc = SCE_GXM_BLEND_FUNC_ADD,
        .alphaFunc = SCE_GXM_BLEND_FUNC_ADD,
        .colorSrc = SCE_GXM_BLEND_FACTOR_SRC_ALPHA,
        .colorDst = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .alphaSrc = SCE_GXM_BLEND_FACTOR_ONE,
        .alphaDst = SCE_GXM_BLEND_FACTOR_ZERO,
    };
    SceGxmFragmentProgram *blended = render_texture_program(&alpha_blend);

    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        run_case(&cases[i], mem, opaque, blended);

    sceGxmUnmapMemory(mem);
    sceKernelFreeMemBlock(block);
    test_exit();
    return 0;
}
