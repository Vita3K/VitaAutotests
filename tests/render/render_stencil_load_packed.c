// Checks which stencil a scene loads when an S8D24 surface has stencil data of its own next to the stencil in its depth.
//
// Every surface is linear, 64 by 64 with a stride of 64, in USER_RW_UNCACHE memory. The CPU writes a depth of 0.5 with
// stencil 0x11 to the depth memory and stencil 0x22 to the stencil memory. A scene with force load on and force store
// off draws two rectangles over everything, a red one where the stencil is 0x11 and a green one where it is 0x22. The
// depth test always passes and nothing writes depth or stencil. The color surface is A8B8G8R8 and starts as zeros.
//
// The test prints how many pixels are red and green, first with the stencil data and then without it.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define BLOCK_BYTES (SIZE * SIZE * 4)
#define PACKED 0x11
#define SEPARATE 0x22
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned char *memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 2 * 3 * BLOCK_BYTES, &error);
    PRINT("allocate the memory", error);
    SceGxmRenderTarget *target;
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    SceGxmFragmentProgram *program = render_color_program(NULL);
    PRINT("create the color program", program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || program == NULL)
        test_exit();

    for (int i = 0; i < 2; i++) {
        const char *name = i == 0 ? "with stencil data" : "without stencil data";
        volatile unsigned int *pixels = (volatile unsigned int *)(memory + i * 3 * BLOCK_BYTES);
        volatile unsigned int *depth_words = pixels + SIZE * SIZE;
        volatile unsigned char *stencils = (volatile unsigned char *)(depth_words + SIZE * SIZE);
        for (int j = 0; j < SIZE * SIZE; j++) {
            pixels[j] = 0;
            depth_words[j] = PACKED << 24 | 0x800000;
            stencils[j] = SEPARATE;
        }

        SceGxmColorSurface color;
        SceGxmDepthStencilSurface depth;
        error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                       SIZE, (void *)pixels);
        if (error == 0)
            error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                                  SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, (void *)depth_words,
                                                  i == 0 ? (void *)stencils : NULL);
        if (error == 0) {
            sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
            error = render_begin_surface(target, NULL, &color, &depth, SIZE, SIZE);
        }
        if (error == 0) {
            sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
            sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
            for (int j = 0; j < 2; j++) {
                sceGxmSetFrontStencilRef(render_context, j == 0 ? PACKED : SEPARATE);
                sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP,
                                          SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0);
                render_rect(program, 0, 0, SIZE, SIZE, 0.25f, j == 0 ? RED : GREEN);
            }
            error = render_end_surface();
        }
        int red = 0, green = 0;
        for (int j = 0; j < SIZE * SIZE; j++) {
            red += pixels[j] == RED;
            green += pixels[j] == GREEN;
        }
        PRINTF(error, "%s: scene", name);
        PRINTF(red, "%s: pixels with the stencil of the depth memory", name);
        PRINTF(green, "%s: pixels with the stencil of the stencil memory", name);
    }
    test_exit();
    return 0;
}
