// How textures of surfaces filter their texels. A scene fills a surface of 32 by 32 pixels with 32 columns, each with
// another value, and a texture of it is drawn larger, with 2 pixels for a texel, and smaller, with 14 texels for 10
// pixels, for each pair of min and mag filter. The surfaces:
// - an A8B8G8R8 color surface, read as U8U8U8U8
// - a D16 depth surface that is stored, read as U16. The values are the depth
// - a DF32 depth surface that is stored, read as F32, a format without linear filters
// The shader reads 32 bit floats, and an F16F16F16F16 surface gets the first two of them as they are.
// A letter tells what the pixels of a row are: P when each one has the value of its nearest texel, L when each one has
// the value between its two nearest texels, a question mark for anything else. No pixel is the same distance from two
// texels.
#include <stdbool.h>

#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "shader_code.h"
#include "test.h"

#define SIZE 64
#define TEXELS 32
#define COLUMN_STEP 8

enum source { COLOR, DEPTH_16, DEPTH_32 };

static const struct {
    const char *name;
    SceGxmTextureFormat texture;
    SceGxmDepthStencilFormat depth;
} sources[] = {
    { "A8B8G8R8", SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 0 },
    { "D16", SCE_GXM_TEXTURE_FORMAT_U16_1RRR, SCE_GXM_DEPTH_STENCIL_FORMAT_D16 },
    { "DF32", SCE_GXM_TEXTURE_FORMAT_F32_1RRR, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32 },
};

// The first two components of a pixel
static volatile float (*pixels)[2];
static SceGxmColorSurface surface;
static SceGxmRenderTarget *target, *small_target;
static SceGxmFragmentProgram *color, *textured;

static float column_value(int i) {
    return i * COLUMN_STEP / 255.0f;
}

static int draw_columns(enum source source, void *memory) {
    SceGxmColorSurface columns;
    SceGxmDepthStencilSurface depth;
    int error;
    if (source == COLOR)
        error = sceGxmColorSurfaceInit(&columns, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, TEXELS,
                                       TEXELS, TEXELS, memory);
    else
        error = sceGxmDepthStencilSurfaceInit(&depth, sources[source].depth, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR,
                                              TEXELS, memory, NULL);
    if (error < 0)
        return error;
    if (source != COLOR)
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    render_begin_surface(small_target, NULL, source == COLOR ? &columns : NULL, source == COLOR ? NULL : &depth, TEXELS,
                         TEXELS);
    if (source != COLOR)
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    for (int i = 0; i < TEXELS; i++)
        render_rect(color, i, 0, i + 1, TEXELS, column_value(i), 0xFF000000u | i * COLUMN_STEP);
    return render_end_surface();
}

static bool is_near(float a, float b) {
    return a - b < 1 / 255.0f && b - a < 1 / 255.0f;
}

// What a row of width pixels has that shows count texels
static char kind_of_row(int row, int width, int count) {
    bool is_point = true, is_linear = true;
    for (int x = 0; x < width; x++) {
        const float place = (x + 0.5f) * count / width;
        const int texel = place;
        const float value = pixels[row * SIZE + x][0];
        // The texel before the place, or the first one, and how far the place is from its center
        const int before = place < 0.5f ? 0 : (int)(place - 0.5f);
        const float part = place < 0.5f ? 0 : place - 0.5f - before;
        const int after = before + 1 < TEXELS ? before + 1 : before;
        is_point = is_point && is_near(value, column_value(texel));
        is_linear = is_linear && is_near(value, column_value(before) * (1 - part) + column_value(after) * part);
    }
    return is_point ? 'P' : is_linear ? 'L' : '?';
}

static void run_source(enum source source, void *memory) {
    static const SceGxmTextureFilter filters[] = { SCE_GXM_TEXTURE_FILTER_POINT, SCE_GXM_TEXTURE_FILTER_LINEAR };
    static const char *const names[] = { "point", "linear" };
    PRINTF(draw_columns(source, memory), "%s: draw the surface", sources[source].name);
    for (int i = 0; i < 4; i++) {
        SceGxmTexture texture;
        int error = sceGxmTextureInitLinear(&texture, memory, sources[source].texture, TEXELS, TEXELS, 0);
        if (error == 0)
            error = sceGxmTextureSetUAddrMode(&texture, SCE_GXM_TEXTURE_ADDR_CLAMP);
        if (error == 0)
            error = sceGxmTextureSetMinFilter(&texture, filters[i >> 1]);
        if (error == 0)
            error = sceGxmTextureSetMagFilter(&texture, filters[i & 1]);
        if (error < 0) {
            PRINTF(error, "%s, min %s, mag %s", sources[source].name, names[i >> 1], names[i & 1]);
            continue;
        }
        render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
        // A row of pixels has the same scale from the top to the bottom
        render_textured_rect(textured, &texture, 0, 0, 64, 1, 0, 0, 1, 1.0f / 64);
        render_textured_rect(textured, &texture, 0, 1, 10, 2, 0, 0, 14.0f / TEXELS, 1.4f / TEXELS);
        error = render_end_surface();
        char line[120];
        const int length = sceClibSnprintf(line, sizeof(line), "%s, min %s, mag %s: %X, larger %c, smaller %c\n",
                                           sources[source].name, names[i >> 1], names[i & 1], (unsigned int)error,
                                           kind_of_row(0, 64, TEXELS), kind_of_row(1, 10, 14));
        test_output(line, length);
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SIZE * SIZE * 8, &error);
    char *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 3 * 4096, &error);
    PRINT("make the memory", error);
    if (pixels == NULL || memory == NULL)
        test_exit();
    PRINT("make the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, SIZE, SIZE, SIZE,
                                 (void *)pixels));
    PRINT("make the render target", render_create_target(SIZE, SIZE, &target));
    PRINT("make the small render target", render_create_target(TEXELS, TEXELS, &small_target));
    color = render_color_program(NULL);
    static shader_code shader;
    textured = shader_texture(&shader, SHADER_READ_FLOAT, &error);
    PRINT("make the program", error);
    if (target == NULL || small_target == NULL || color == NULL || textured == NULL)
        test_exit();

    for (int i = COLOR; i <= DEPTH_32; i++)
        run_source(i, memory + i * 4096);

    test_exit();
    return 0;
}
