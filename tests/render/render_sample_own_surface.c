// Checks what a scene reads when it samples the surface it draws to, and nothing read that surface before. The
// surface is linear, 32x32 pixels, so it is a single tile, in USER_RW_UNCACHE memory mapped for GPU reads and
// writes. A round uses memory that nothing used before. A scene fills the surface with a color, written
// 0xAABBGGRR. The next scene fills it with another color, then draws the surface as a texture with point
// filtering over its lower half, one texture pixel for each drawn one, with no wait between the scenes. A
// texture with smaller pixels than the surface is as many times wider. Some textures hold only the upper half. The
// cases named "twice" run both scenes a second time on the same memory. After sceGxmFinish the test looks at the
// surface's memory. A case runs 4 rounds and prints the first four words of the lower half, how many words of all the
// lower halves are equal to the one of those in the same column, counted modulo four, and how many of the upper halves
// are equal to the first word.
#include <stdbool.h>

#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 32u
#define PIXELS (SIZE * SIZE)
#define ROUNDS 4
// Both halves of these are half floats from 0.625 to 0.875
#define FIRST_HALVES 0x3AFF3A00u
#define SECOND_HALVES 0x39003B00u
#define FIRST_COLOR 0xFF5500FFu
#define SECOND_COLOR 0xFF22CC88u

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

static void run_case(const char *name, SceGxmColorFormat format, SceGxmTextureFormat texture_format,
                     unsigned int texture_bytes, unsigned int texture_height, unsigned int times) {
    const bool halves = texture_format == SCE_GXM_TEXTURE_FORMAT_F16F16_GRGR;
    int error = 0;
    SceGxmFragmentProgram *fill = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    SceGxmFragmentProgram *sample = NULL;
    if (fill != NULL)
        sample = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    if (sample == NULL) {
        PRINTF(error, "%s: programs", name);
        return;
    }
    volatile unsigned int *surfaces = surface_memory(ROUNDS * PIXELS * 4);

    for (unsigned int i = 0; i < ROUNDS * times && error == 0; i++) {
        volatile unsigned int *surface = surfaces + i / times * PIXELS;
        SceGxmTexture texture;
        error = sceGxmTextureInitLinear(&texture, (const void *)surface, texture_format, SIZE * (4 / texture_bytes),
                                        texture_height, 0);
        if (error == 0)
            error = begin_scene(surface, format);
        if (error == 0) {
            render_rect(fill, 0, 0, SIZE, SIZE, 0, halves ? FIRST_HALVES : FIRST_COLOR);
            error = sceGxmEndScene(render_context, NULL, NULL);
        }
        if (error == 0)
            error = begin_scene(surface, format);
        if (error == 0) {
            render_rect(fill, 0, 0, SIZE, SIZE, 0, halves ? SECOND_HALVES : SECOND_COLOR);
            render_textured_rect(sample, &texture, 0, SIZE / 2, SIZE, SIZE, 0, texture_height == SIZE ? 0.5f : 0,
                                 texture_bytes / 4.0f, 1);
            error = sceGxmEndScene(render_context, NULL, NULL);
        }
        if (error != 0 || i % times == times - 1)
            sceGxmFinish(render_context);
    }
    const volatile unsigned int *lower = surfaces + PIXELS / 2;
    const unsigned int first[4] = { lower[0], lower[1], lower[2], lower[3] };
    const unsigned int filled = surfaces[0];
    unsigned int same = 0, upper = 0;
    for (unsigned int round = 0; round < ROUNDS; round++) {
        for (unsigned int i = 0; i < PIXELS / 2; i++) {
            upper += surfaces[round * PIXELS + i] == filled;
            same += lower[round * PIXELS + i] == first[i % 4];
        }
    }
    PRINTF(error, "%s: scenes", name);
    for (int i = 0; i < 4; i++)
        PRINTF(first[i], "%s: word %d of the lower half", name, i);
    PRINTF(same, "%s: words equal to those", name);
    PRINTF(filled, "%s: first word of the surface", name);
    PRINTF(upper, "%s: words of the upper halves equal to it", name);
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

    run_case("A8R8G8B8 as A8R8G8B8", SCE_GXM_COLOR_FORMAT_A8R8G8B8, SCE_GXM_TEXTURE_FORMAT_A8R8G8B8, 4, SIZE, 1);
    run_case("A8R8G8B8 as R8", SCE_GXM_COLOR_FORMAT_A8R8G8B8, SCE_GXM_TEXTURE_FORMAT_U8_RRRR, 1, SIZE, 1);
    run_case("A8R8G8B8 as A8R8G8B8 of its upper half", SCE_GXM_COLOR_FORMAT_A8R8G8B8, SCE_GXM_TEXTURE_FORMAT_A8R8G8B8,
             4, SIZE / 2, 1);
    run_case("A8R8G8B8 as G16R16F of its upper half", SCE_GXM_COLOR_FORMAT_A8R8G8B8, SCE_GXM_TEXTURE_FORMAT_F16F16_GRGR,
             4, SIZE / 2, 1);
    run_case("A8B8G8R8 as A8B8G8R8", SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, 4, SIZE, 1);
    run_case("A8B8G8R8 as R8", SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_TEXTURE_FORMAT_U8_RRRR, 1, SIZE, 1);
    run_case("A8B8G8R8 as A8B8G8R8 of its upper half", SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8,
             4, SIZE / 2, 1);
    run_case("A8B8G8R8 as G16R16F of its upper half", SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_TEXTURE_FORMAT_F16F16_GRGR,
             4, SIZE / 2, 1);
    run_case("A8R8G8B8 as A8R8G8B8, twice", SCE_GXM_COLOR_FORMAT_A8R8G8B8, SCE_GXM_TEXTURE_FORMAT_A8R8G8B8, 4, SIZE, 2);
    run_case("A8R8G8B8 as R8, twice", SCE_GXM_COLOR_FORMAT_A8R8G8B8, SCE_GXM_TEXTURE_FORMAT_U8_RRRR, 1, SIZE, 2);
    run_case("A8R8G8B8 as A8R8G8B8 of its upper half, twice", SCE_GXM_COLOR_FORMAT_A8R8G8B8,
             SCE_GXM_TEXTURE_FORMAT_A8R8G8B8, 4, SIZE / 2, 2);
    run_case("A8R8G8B8 as G16R16F of its upper half, twice", SCE_GXM_COLOR_FORMAT_A8R8G8B8,
             SCE_GXM_TEXTURE_FORMAT_F16F16_GRGR, 4, SIZE / 2, 2);
    run_case("A8B8G8R8 as A8B8G8R8, twice", SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, 4, SIZE, 2);
    run_case("A8B8G8R8 as R8, twice", SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_TEXTURE_FORMAT_U8_RRRR, 1, SIZE, 2);
    run_case("A8B8G8R8 as A8B8G8R8 of its upper half, twice", SCE_GXM_COLOR_FORMAT_A8B8G8R8,
             SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, 4, SIZE / 2, 2);
    run_case("A8B8G8R8 as G16R16F of its upper half, twice", SCE_GXM_COLOR_FORMAT_A8B8G8R8,
             SCE_GXM_TEXTURE_FORMAT_F16F16_GRGR, 4, SIZE / 2, 2);
    test_exit();
    return 0;
}
