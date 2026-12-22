// Checks which component of a surface each part of a texture's pixels comes from, when nothing read the surface
// before. Every surface is linear, 64x64 pixels, in USER_RW_UNCACHE memory mapped for GPU reads and writes.
// A round uses memory that nothing used before. A scene fills the surface with a color, written 0xAABBGGRR, and
// the next draws it, as a texture with point filtering, over an A8B8G8R8 surface, one texture pixel for each
// drawn one, with no wait between them. A texture with smaller pixels than the surface is as many times wider.
// After sceGxmFinish the test compares the drawn pixels.
// A case runs 4 rounds and prints the first four drawn pixels, how many pixels of all rounds are equal to the
// one of those in the same column, counted modulo four, and the first pixel of the surface in memory.
// The colors have other values in red and blue. In the one of F16F16 both halves of a surface pixel are from
// 0.75 to 1.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define ROUNDS 4
#define COLOR 0xFF5500FFu
#define HALF_COLOR 0x3AFF3A00u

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
static int begin_scene(volatile void *memory, SceGxmColorFormat format) {
    static const float half = SIZE / 2.0f;
    static const float matrix[16] = {
        2.0f / SIZE, 0, 0, 0, 0, -2.0f / SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
    };
    SceGxmColorSurface surface;
    int result =
        sceGxmColorSurfaceInit(&surface, format, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                               SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE, (void *)memory);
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

static void run_case(const char *name, unsigned int color, SceGxmColorFormat format, unsigned int bytes,
                     SceGxmTextureFormat texture_format, unsigned int texture_bytes) {
    int error = 0;
    SceGxmFragmentProgram *fill = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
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
        error = sceGxmTextureInitLinear(&texture, (const void *)surface, texture_format, SIZE * (bytes / texture_bytes),
                                        SIZE, 0);
        if (error == 0)
            error = begin_scene(surface, format);
        if (error == 0) {
            render_rect(fill, 0, 0, SIZE, SIZE, 0, color);
            error = sceGxmEndScene(render_context, NULL, NULL);
        }
        if (error == 0)
            error = begin_scene(drawn + round * PIXELS, SCE_GXM_COLOR_FORMAT_A8B8G8R8);
        if (error == 0) {
            render_textured_rect(sample, &texture, 0, 0, SIZE, SIZE, 0, 0, (float)texture_bytes / bytes, 1);
            error = sceGxmEndScene(render_context, NULL, NULL);
        }
        sceGxmFinish(render_context);
    }
    const unsigned int first[4] = { drawn[0], drawn[1], drawn[2], drawn[3] };
    unsigned int same = 0;
    for (unsigned int i = 0; i < ROUNDS * PIXELS; i++)
        same += drawn[i] == first[i % 4];
    PRINTF(error, "%s: scenes", name);
    for (int i = 0; i < 4; i++)
        PRINTF(first[i], "%s: drawn pixel %d", name, i);
    PRINTF(same, "%s: pixels equal to those", name);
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

    run_case("A8R3G3B2 as A8R3G3B2", COLOR, SCE_GXM_COLOR_FORMAT_U8U3U3U2_ARGB, 2, SCE_GXM_TEXTURE_FORMAT_U8U3U3U2_ARGB,
             2);
    run_case("A8R8G8B8 as G16R16F", HALF_COLOR, SCE_GXM_COLOR_FORMAT_A8R8G8B8, 4, SCE_GXM_TEXTURE_FORMAT_F16F16_GRGR,
             4);
    run_case("A8B8G8R8 as G16R16F", HALF_COLOR, SCE_GXM_COLOR_FORMAT_A8B8G8R8, 4, SCE_GXM_TEXTURE_FORMAT_F16F16_GRGR,
             4);
    run_case("A8R8G8B8 as R8", COLOR, SCE_GXM_COLOR_FORMAT_A8R8G8B8, 4, SCE_GXM_TEXTURE_FORMAT_U8_RRRR, 1);
    run_case("A8B8G8R8 as R8", COLOR, SCE_GXM_COLOR_FORMAT_A8B8G8R8, 4, SCE_GXM_TEXTURE_FORMAT_U8_RRRR, 1);
    test_exit();
    return 0;
}
