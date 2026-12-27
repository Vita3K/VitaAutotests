// Checks what a texture of one format samples from the memory of a surface of another format with the same
// pixel size, when nothing read the surface before. Every surface is linear, 64x64 pixels, in USER_RW_UNCACHE
// memory mapped for GPU reads and writes.
// A round uses memory that nothing used before. A scene fills the surface with one color, and the next draws it,
// as a texture of the other format with point filtering, over an A8B8G8R8 surface, with no wait between them.
// After sceGxmFinish the test compares the drawn pixels.
// A case runs 4 rounds and prints the first drawn pixel, and how many pixels of all rounds are equal to it.
// Then it prints the first pixel of the surface in memory.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define ROUNDS 4
// Red, blue and alpha at 1 and green at 0
#define COLOR 0xFFFF00FFu

static SceGxmRenderTarget *target;

static volatile void *surface_memory(unsigned int size) {
    int error = 0;
    volatile void *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }
    return memory;
}

// Starts a scene on the surface at memory. Returns the first error or 0.
static int begin_scene(volatile void *memory, SceGxmColorFormat format, SceGxmOutputRegisterSize size) {
    static const float half = SIZE / 2.0f;
    static const float matrix[16] = {
        2.0f / SIZE, 0, 0, 0, 0, -2.0f / SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
    };
    SceGxmColorSurface surface;
    int result = sceGxmColorSurfaceInit(&surface, format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                        SCE_GXM_COLOR_SURFACE_SCALE_NONE, size, SIZE, SIZE, SIZE, (void *)memory);
    if (result < 0)
        return result;
    result = sceGxmBeginScene(render_context, 0, target, NULL, NULL, NULL, &surface, NULL);
    if (result < 0)
        return result;
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, half, half, half, -half, 0.0f, 1.0f);
    render_set_transform(matrix);
    return 0;
}

static void run_case(const char *name, SceGxmColorFormat format, SceGxmOutputRegisterFormat output,
                     SceGxmTextureFormat texture_format, unsigned int bytes, unsigned int color) {
    int error = 0;
    SceGxmFragmentProgram *fill = render_color_program_output(NULL, output, &error);
    SceGxmFragmentProgram *sample = NULL;
    if (fill != NULL)
        sample = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    if (sample == NULL) {
        PRINTF(error, "%s: programs", name);
        return;
    }
    volatile unsigned char *surfaces = surface_memory(ROUNDS * PIXELS * bytes);
    volatile unsigned int *drawn = surface_memory(ROUNDS * PIXELS * 4);

    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        volatile unsigned char *surface = surfaces + round * PIXELS * bytes;
        SceGxmTexture texture;
        error = sceGxmTextureInitLinear(&texture, (const void *)surface, texture_format, SIZE, SIZE, 0);
        if (error == 0)
            error = begin_scene(surface, format,
                                output == SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4 ? SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT
                                                                               : SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT);
        if (error == 0) {
            render_rect(fill, 0, 0, SIZE, SIZE, 0, color);
            error = sceGxmEndScene(render_context, NULL, NULL);
        }
        if (error == 0)
            error =
                begin_scene(drawn + round * PIXELS, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT);
        if (error == 0) {
            render_textured_rect(sample, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
            error = sceGxmEndScene(render_context, NULL, NULL);
        }
        sceGxmFinish(render_context);
    }
    const unsigned int first = drawn[0];
    unsigned int same = 0;
    for (unsigned int i = 0; i < ROUNDS * PIXELS; i++)
        same += drawn[i] == first;
    PRINTF(error, "%s: scenes", name);
    PRINTF(first, "%s: first drawn pixel", name);
    PRINTF(same, "%s: pixels equal to it", name);
    PRINTF(bytes == 2 ? *(volatile unsigned short *)surfaces : *(volatile unsigned int *)surfaces,
           "%s: first pixel in memory", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    if (created < 0)
        test_exit();

    run_case("A8R3G3B2 as R5G6B5", SCE_GXM_COLOR_FORMAT_U8U3U3U2_ARGB, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
             SCE_GXM_TEXTURE_FORMAT_R5G6B5, 2, COLOR);
    run_case("R5G6B5 as A8R3G3B2", SCE_GXM_COLOR_FORMAT_R5G6B5, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
             SCE_GXM_TEXTURE_FORMAT_U8U3U3U2_ARGB, 2, COLOR);
    run_case("A4B4G4R4 as R5G6B5", SCE_GXM_COLOR_FORMAT_U4U4U4U4_ABGR, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
             SCE_GXM_TEXTURE_FORMAT_R5G6B5, 2, COLOR);
    run_case("A2B10G10R10F as A8B8G8R8", SCE_GXM_COLOR_FORMAT_U2F10F10F10_ABGR, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4,
             SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, 4, COLOR);
    run_case("SE5M9M9M9_BGR as A8B8G8R8", SCE_GXM_COLOR_FORMAT_SE5M9M9M9_BGR, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4,
             SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, 4, COLOR);
    run_case("SE5M9M9M9_RGB as A8B8G8R8", SCE_GXM_COLOR_FORMAT_SE5M9M9M9_RGB, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4,
             SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, 4, COLOR);
    // Textures with alpha, or a blue of 10 bits, in the lowest bits. These colors give each component 0 or 1.
    run_case("A8B8G8R8 as R10G10B10A2", SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
             SCE_GXM_TEXTURE_FORMAT_U10U10U10U2_RGBA, 4, 0xFFC00FFC);
    run_case("A8B8G8R8 as R11G11B10F", SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
             SCE_GXM_TEXTURE_FORMAT_F11F11F10_RGB, 4, 0x780F0000);
    run_case("G8R8 as R5G5B5A1", SCE_GXM_COLOR_FORMAT_U8U8_GR, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
             SCE_GXM_TEXTURE_FORMAT_U5U5U5U1_RGBA, 2, 0x0000F83E);
    test_exit();
    return 0;
}
