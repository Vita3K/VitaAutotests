// Checks surfaces that use the same memory in turn, as a game does with the render targets of the steps of a frame.
// All of them start at the same address: a linear one with 128x128 pixels, a linear one with 64x64 pixels and a
// shorter stride, a swizzled one with 128x128 pixels, and a swizzled one with 128x64 pixels, which has half of its
// pixels at other places than the one before. A scene draws one with a color for each quarter, and the next scene
// draws it 1:1 with point filtering over a linear surface, before the memory is used for the next one. All of them are
// A8B8G8R8 surfaces.
// Nothing waits between the scenes. After sceGxmFinish the test counts the right pixels that were drawn from each one.
// All of it runs 3 times with other colors and other memory for the surfaces. The test prints the sums of the counts.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define PIXELS (128u * 128u)
#define SURFACES 4u
#define ROUNDS 3u

static const struct {
    const char *name;
    unsigned int width, height;
    SceGxmColorSurfaceType type;
} surfaces[SURFACES] = {
    { "128x128", 128, 128, SCE_GXM_COLOR_SURFACE_LINEAR },
    { "64x64", 64, 64, SCE_GXM_COLOR_SURFACE_LINEAR },
    { "swizzled 128x128", 128, 128, SCE_GXM_COLOR_SURFACE_SWIZZLED },
    { "swizzled 128x64", 128, 64, SCE_GXM_COLOR_SURFACE_SWIZZLED },
};

static SceGxmRenderTarget *targets[SURFACES];
static SceGxmFragmentProgram *fill, *sample;

static unsigned int get_color(unsigned int index, unsigned int quarter, unsigned int round) {
    return 0xFF000000u | (index * 50 + 40) << 16 | (quarter * 60 + 20) << 8 | (round * 70 + 30);
}

static int begin_scene(unsigned int index, SceGxmColorSurfaceType type, volatile unsigned int *pixels) {
    static float matrices[SURFACES][16];
    const unsigned int width = surfaces[index].width;
    const unsigned int height = surfaces[index].height;
    SceGxmColorSurface color;
    int result
        = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, type, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                 SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width, height, width, (void *)pixels);
    if (result == 0)
        result = sceGxmBeginScene(render_context, 0, targets[index], NULL, NULL, NULL, &color, NULL);
    if (result < 0)
        return result;
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, width / 2.0f, width / 2.0f, height / 2.0f, height / -2.0f, 0.0f, 1.0f);
    // From pixels to clip space
    float *matrix = matrices[index];
    matrix[0] = 2.0f / width;
    matrix[5] = -2.0f / height;
    matrix[10] = 1;
    matrix[12] = -1;
    matrix[13] = 1;
    matrix[15] = 1;
    render_set_transform(matrix);
    return 0;
}

// Draws the surface with that index to memory, and then a texture of it to output
static int draw_and_sample(unsigned int index, unsigned int round, volatile unsigned int *memory,
                           volatile unsigned int *output) {
    const SceGxmColorSurfaceType type = surfaces[index].type;
    const unsigned int width = surfaces[index].width;
    const unsigned int height = surfaces[index].height;
    int result = begin_scene(index, type, memory);
    if (result < 0)
        return result;
    for (unsigned int i = 0; i < 4; i++) {
        const unsigned int x = i % 2 * width / 2;
        const unsigned int y = i / 2 * height / 2;
        render_rect(fill, x, y, x + width / 2, y + height / 2, 0, get_color(index, i, round));
    }
    result = sceGxmEndScene(render_context, NULL, NULL);

    SceGxmTexture texture;
    if (result == 0 && type == SCE_GXM_COLOR_SURFACE_LINEAR)
        result = sceGxmTextureInitLinear(&texture, (const void *)memory, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, width, height,
                                         0);
    else if (result == 0)
        result = sceGxmTextureInitSwizzled(&texture, (const void *)memory, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, width,
                                           height, 0);
    if (result == 0)
        result = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (result == 0)
        result = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (result == 0)
        result = begin_scene(index, SCE_GXM_COLOR_SURFACE_LINEAR, output);
    if (result < 0)
        return result;
    render_textured_rect(sample, &texture, 0, 0, width, height, 0, 0, 1, 1);
    return sceGxmEndScene(render_context, NULL, NULL);
}

static unsigned int count_right(unsigned int index, unsigned int round, const volatile unsigned int *output) {
    const unsigned int width = surfaces[index].width;
    const unsigned int height = surfaces[index].height;
    unsigned int count = 0;
    for (unsigned int y = 0; y < height; y++) {
        for (unsigned int x = 0; x < width; x++)
            count += output[y * width + x] == get_color(index, y / (height / 2) * 2 + x / (width / 2), round);
    }
    return count;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    for (unsigned int i = 0; i < SURFACES && error == 0; i++)
        error = render_create_target(surfaces[i].width, surfaces[i].height, &targets[i]);
    PRINT("create the render targets", error);
    if (error < 0)
        test_exit();
    fill = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    if (fill != NULL)
        sample = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the programs", error);
    if (error < 0)
        test_exit();
    // The outputs, and then the memory of the surfaces for each round
    volatile unsigned int *outputs = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                           (SURFACES + ROUNDS) * PIXELS * 4, &error);
    PRINT("allocate memory", error);
    if (outputs == NULL)
        test_exit();

    unsigned int right[SURFACES] = { 0 };
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        for (unsigned int i = 0; i < SURFACES && error == 0; i++)
            error = draw_and_sample(i, round, outputs + (SURFACES + round) * PIXELS, outputs + i * PIXELS);
        sceGxmFinish(render_context);
        for (unsigned int i = 0; i < SURFACES; i++)
            right[i] += count_right(i, round, outputs + i * PIXELS);
    }
    PRINT("draw the scenes", error);
    for (unsigned int i = 0; i < SURFACES; i++)
        PRINTF(right[i], "%s: right pixels", surfaces[i].name);
    test_exit();
    return 0;
}
