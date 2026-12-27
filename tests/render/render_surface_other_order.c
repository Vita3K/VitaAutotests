// What a scene that draws to the same memory as the scene before, with the same size of pixels but another order of the
// components, leaves of the older pixels, and what a texture of the surface gives after it.
//
// The surface is linear and has 32 by 32 pixels, in memory that is new for each case. The first scene draws FIRST over
// all of it with one format, the second one draws SECOND with the other format over the right half, or over all of it.
// Then a third scene draws a texture of the surface over an A8B8G8R8 output, 1:1 with point filters. Every scene is
// waited for, and the CPU reads nothing before the third one is done.
// The test prints a pixel of both halves, in memory and in the output.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 32
#define PIXELS (SIZE * SIZE)
#define CASE_BYTES (PIXELS * 4)
#define FIRST 0x60509030
#define SECOND 0x40A02080
#define COUNT(array) (int)(sizeof(array) / sizeof((array)[0]))

#define CASE(first, second, texture, bytes) \
    { #first " then " #second, SCE_GXM_COLOR_FORMAT_##first, SCE_GXM_COLOR_FORMAT_##second, \
      SCE_GXM_TEXTURE_FORMAT_##texture, bytes }
static const struct {
    const char *name;
    SceGxmColorFormat first, second;
    SceGxmTextureFormat texture;
    int bytes;
} cases[] = {
    CASE(U8_R, U8_A, U8_000R, 1),
    CASE(U8_A, U8_R, U8_000R, 1),
    CASE(U8U8_GR, U8U8_RG, U8U8_00GR, 2),
    CASE(U8U8_GR, U8U8_RA, U8U8_00GR, 2),
    CASE(U8U8_RA, U8U8_AR, U8U8_00GR, 2),
    CASE(U8U8_AR, U8U8_GR, U8U8_00GR, 2),
    CASE(U8U8U8U8_ABGR, U8U8U8U8_ARGB, U8U8U8U8_ABGR, 4),
    CASE(U8U8U8U8_BGRA, U8U8U8U8_ABGR, U8U8U8U8_ABGR, 4),
};

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_program, *texture_program;

static int begin_scene(volatile void *memory, SceGxmColorFormat format) {
    SceGxmColorSurface surface;
    const int error = sceGxmColorSurfaceInit(&surface, format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                             SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                             SIZE, SIZE, SIZE, (void *)memory);
    return error < 0 ? error : render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
}

static int draw(volatile void *memory, SceGxmColorFormat format, int left, unsigned int color) {
    const int error = begin_scene(memory, format);
    if (error < 0)
        return error;
    render_rect(color_program, left, 0, SIZE, SIZE, 0.5f, color);
    return render_end_surface();
}

static int draw_texture(const volatile void *memory, SceGxmTextureFormat format, volatile unsigned int *output) {
    SceGxmTexture texture;
    int error = sceGxmTextureInitLinear(&texture, (const void *)memory, format, SIZE, SIZE, 0);
    if (error < 0)
        return error;
    sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    error = begin_scene(output, SCE_GXM_COLOR_FORMAT_A8B8G8R8);
    if (error < 0)
        return error;
    render_textured_rect(texture_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
    return render_end_surface();
}

static unsigned int pixel(const volatile unsigned char *memory, int x, int bytes) {
    unsigned int value = 0;
    for (int i = 0; i < bytes; i++)
        value |= (unsigned int)memory[(4 * SIZE + x) * bytes + i] << (8 * i);
    return value;
}

static void run_case(int index, int whole, volatile unsigned char *memory) {
    const char *name = cases[index].name, *drawn = whole ? "all" : "right half";
    volatile unsigned int *output = (volatile unsigned int *)(memory + CASE_BYTES);
    int error = draw(memory, cases[index].first, 0, FIRST);
    if (error == 0)
        error = draw(memory, cases[index].second, whole ? 0 : SIZE / 2, SECOND);
    if (error == 0)
        error = draw_texture(memory, cases[index].texture, output);
    PRINTF(error, "%s, %s: draw", name, drawn);
    if (error < 0)
        return;
    PRINTF(output[4 * SIZE + 4], "%s, %s: left of the texture", name, drawn);
    PRINTF(output[4 * SIZE + SIZE - 4], "%s, %s: right of the texture", name, drawn);
    PRINTF(pixel(memory, 4, cases[index].bytes), "%s, %s: left in memory", name, drawn);
    PRINTF(pixel(memory, SIZE - 4, cases[index].bytes), "%s, %s: right in memory", name, drawn);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned char *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                           2 * COUNT(cases) * 2 * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    color_program = render_color_program(NULL);
    texture_program = render_texture_program(NULL);
    PRINT("create the programs", color_program == NULL || texture_program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || color_program == NULL || texture_program == NULL)
        test_exit();

    for (int i = 0; i < 2 * COUNT(cases); i++)
        run_case(i / 2, i % 2, memory + i * 2 * CASE_BYTES);
    test_exit();
    return 0;
}
