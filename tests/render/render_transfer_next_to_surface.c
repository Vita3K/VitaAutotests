// Checks that a transfer to memory next to a surface leaves the surface as it is when its stride reaches over it. The
// surface is 64x64 pixels, A8B8G8R8 linear, in USER_RW_UNCACHE memory mapped for GPU reads and writes. The CPU writes
// white to its memory once and never uses it again. First 4 scenes clear another surface, and the CPU reads that after
// each. Then a scene clears the surface to a color, sceGxmFinish returns, and a transfer fills one pixel 4 KiB before
// the surface, with a stride of 8 KiB. The next scene draws the surface as a texture over the other one. The test
// prints how many pixels of the other surface have the color then, and the pixel the transfer filled.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define PAGE_WORDS 1024u
#define READS 4
#define COLOR 0xFF2040C0u
#define FILL_COLOR 0x5A5A5A5Au

static SceGxmRenderTarget *target;
static const float identity[16] = {
    1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1,
};

// Starts a scene on a surface at pixels. Returns the first error or 0.
static int begin_surface(volatile unsigned int *pixels) {
    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                       SIZE, (void *)pixels);
    if (error == 0)
        error = sceGxmBeginScene(render_context, 0, target, NULL, NULL, NULL, &surface, NULL);
    if (error != 0)
        return error;
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, SIZE / 2.0f, SIZE / 2.0f, SIZE / 2.0f, -(SIZE / 2.0f), 0.0f, 1.0f);
    render_set_transform(identity);
    return 0;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", error);
    if (error < 0)
        test_exit();
    SceGxmFragmentProgram *sample = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the program", error);
    if (sample == NULL)
        test_exit();
    volatile unsigned int *filled =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, (PAGE_WORDS + 2 * PIXELS) * 4, &error);
    if (filled == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }
    volatile unsigned int *surface = filled + PAGE_WORDS;
    volatile unsigned int *output = surface + PIXELS;
    for (unsigned int i = 0; i < PIXELS; i++)
        surface[i] = 0xFFFFFFFFu;

    SceGxmTexture texture;
    error = sceGxmTextureInitLinear(&texture, (const void *)surface, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, SIZE, SIZE, 0);
    unsigned int black = 0;
    for (unsigned int i = 0; i < READS && error == 0; i++) {
        error = begin_surface(output);
        if (error == 0) {
            render_clear(0xFF000000u);
            error = sceGxmEndScene(render_context, NULL, NULL);
        }
        sceGxmFinish(render_context);
        black += output[0] == 0xFF000000u;
    }
    if (error == 0)
        error = begin_surface(surface);
    if (error == 0) {
        render_clear(COLOR);
        error = sceGxmEndScene(render_context, NULL, NULL);
    }
    sceGxmFinish(render_context);
    if (error == 0)
        error = sceGxmTransferFill(FILL_COLOR, SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR, (void *)filled, 0, 0, 1, 1,
                                   2 * PAGE_WORDS * 4, NULL, 0, NULL);
    sceGxmTransferFinish();
    if (error == 0)
        error = begin_surface(output);
    if (error == 0) {
        render_textured_rect(sample, &texture, -1, 1, 1, -1, 0, 0, 1, 1);
        error = sceGxmEndScene(render_context, NULL, NULL);
    }
    sceGxmFinish(render_context);
    unsigned int right = 0;
    for (unsigned int i = 0; i < PIXELS; i++)
        right += output[i] == COLOR;
    PRINT("scenes and transfers", error);
    // Without a read by the CPU an emulator may not have the first of these in memory
    PRINT("the other surface was black at least once", black > 0);
    PRINT("pixels with the color of the surface", right);
    PRINT("the pixel the transfer filled", filled[0]);
    test_exit();
    return 0;
}
