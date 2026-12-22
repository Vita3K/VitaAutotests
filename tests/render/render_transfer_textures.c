// Checks that a scene samples what the transfers before it wrote to its texture. Every surface and
// texture is A8B8G8R8 linear in USER_RW_UNCACHE memory mapped for GPU reads and writes. The source
// surface is 1024x1024 pixels, the textures and the surface they are drawn to are 64x64. The CPU reads
// the source surface and the small surface after a scene of their own first.
// A round has no wait between its steps, only the fragment transfer sync flags on the scenes and the
// transfers order them:
// - a scene clears the source surface to one color
// - sceGxmTransferCopy copies 64x64 pixels of it to texture A
// - sceGxmTransferFill fills texture B, which nothing else writes, with another color
// - a scene draws A over the left half of the small surface and B over the right half
// Then sceGxmFinish and sceGxmTransferFinish return, and the test counts the pixels of each half that
// hold the color of the round. It runs 8 rounds, each with two colors that weren't used before, and
// prints the sums.
// Then it runs 8 rounds with a texture that is a 64x64 surface too. It does so twice, with surface C, which
// the CPU reads after a scene of its own first, and with surface D, which the CPU never accesses. In a
// round, ordered the same way:
// - a scene clears the surface to one color
// - sceGxmTransferFill fills the lower half of the surface with another color
// - a scene draws the surface over the small surface
// The test counts the pixels of the upper half of the small surface that hold the color of the scene, and
// the ones of the lower half that hold the color of the fill, and prints the sums.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SOURCE_SIZE 1024u
#define SOURCE_PIXELS (SOURCE_SIZE * SOURCE_SIZE)
#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define ROUNDS 8
#define COPY_COLOR(round) (0xFF000000u | ((round) + 1) * 0x10u)
#define FILL_COLOR(round) (0xFF000000u | ((round) + 1) * 0x1000u)
#define SCENE_COLOR(round) (0xFF000000u | ((round) + 1) * 0x100000u)
#define LOWER_COLOR(round) (0xFF000000u | ((round) + 1) * 0x101000u)
#define WHITE 0xFFFFFFFFu
#define FORMAT SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR
#define LINEAR SCE_GXM_TRANSFER_LINEAR

static float matrix[16];

// Starts a scene on a square surface at memory. Returns the first error or 0.
static int begin_scene(SceGxmRenderTarget *target, volatile unsigned int *memory, unsigned int size) {
    const float half = size / 2.0f;
    const float to_clip[16] = {
        1.0f / half, 0, 0, 0, 0, -1.0f / half, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
    };
    for (int i = 0; i < 16; i++)
        matrix[i] = to_clip[i];
    SceGxmColorSurface surface;
    int result = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                        SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, size,
                                        size, size, (void *)memory);
    if (result < 0)
        return result;
    result = sceGxmBeginScene(render_context, SCE_GXM_SCENE_FRAGMENT_TRANSFER_SYNC, target, NULL, NULL, NULL, &surface,
                              NULL);
    if (result < 0)
        return result;
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, half, half, half, -half, 0.0f, 1.0f);
    render_set_transform(matrix);
    return 0;
}

static int clear_surface(SceGxmRenderTarget *target, volatile unsigned int *memory, unsigned int size,
                         unsigned int color) {
    const int result = begin_scene(target, memory, size);
    if (result < 0)
        return result;
    render_clear(color);
    return sceGxmEndScene(render_context, NULL, NULL);
}

static unsigned int count_color(const volatile unsigned int *memory, unsigned int pixels, unsigned int color) {
    unsigned int count = 0;
    for (unsigned int i = 0; i < pixels; i++)
        count += memory[i] == color;
    return count;
}

// Counts the pixels of the half of the small surface from column x that hold color
static unsigned int count_half(const volatile unsigned int *memory, unsigned int x, unsigned int color) {
    unsigned int count = 0;
    for (unsigned int y = 0; y < SIZE; y++)
        count += count_color(memory + y * SIZE + x, SIZE / 2, color);
    return count;
}

// Memory for surfaces, which ends the test when it can't be made
static volatile unsigned int *surface_memory(unsigned int size) {
    int error = 0;
    void *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }
    return memory;
}

// The rounds with a texture that is a surface too
static void filled_surface(char name, int read_first, SceGxmRenderTarget *target, SceGxmFragmentProgram *program,
                           volatile unsigned int *drawn) {
    volatile unsigned int *surface = surface_memory(PIXELS * 4);
    SceGxmTexture texture;
    PRINTF(sceGxmTextureInitLinear(&texture, (const void *)surface, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SIZE, SIZE,
                                   0),
           "init texture %c", name);
    sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);

    int error = clear_surface(target, surface, SIZE, WHITE);
    sceGxmFinish(render_context);
    if (read_first)
        PRINTF(count_color(surface, PIXELS, WHITE), "pixels of surface %c alone", name);

    unsigned int upper = 0, lower = 0;
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        error = clear_surface(target, surface, SIZE, SCENE_COLOR(round));
        const int fill = sceGxmTransferFill(LOWER_COLOR(round), FORMAT, (void *)surface, 0, SIZE / 2, SIZE, SIZE / 2,
                                            SIZE * 4, NULL, SCE_GXM_TRANSFER_FRAGMENT_SYNC, NULL);
        const int begin = begin_scene(target, drawn, SIZE);
        if (begin == 0)
            render_textured_rect(program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
        const int end = begin == 0 ? sceGxmEndScene(render_context, NULL, NULL) : begin;
        sceGxmFinish(render_context);
        const int finish = sceGxmTransferFinish();
        if (error == 0)
            error = fill < 0 ? fill : end < 0 ? end : finish;
        upper += count_color(drawn, PIXELS / 2, SCENE_COLOR(round));
        lower += count_color(drawn + PIXELS / 2, PIXELS / 2, LOWER_COLOR(round));
    }
    PRINTF(error, "scenes and transfers with surface %c", name);
    PRINTF(upper, "pixels drawn with the color of the scene, surface %c", name);
    PRINTF(lower, "pixels drawn with the color of the fill, surface %c", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    SceGxmRenderTarget *source_target, *small_target;
    int created = render_create_target(SOURCE_SIZE, SOURCE_SIZE, &source_target);
    if (created >= 0)
        created = render_create_target(SIZE, SIZE, &small_target);
    PRINT("create the render targets", created);
    SceGxmFragmentProgram *program = render_texture_program(NULL);
    if (created < 0 || program == NULL)
        test_exit();

    volatile unsigned int *source = surface_memory(SOURCE_PIXELS * 4);
    volatile unsigned int *drawn = surface_memory(PIXELS * 4);
    volatile unsigned int *texels[2];
    SceGxmTexture textures[2];
    for (int i = 0; i < 2; i++) {
        texels[i] = surface_memory(PIXELS * 4);
        for (unsigned int k = 0; k < PIXELS; k++)
            texels[i][k] = WHITE;
        PRINTF(sceGxmTextureInitLinear(&textures[i], (const void *)texels[i], SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR,
                                       SIZE, SIZE, 0),
               "init texture %c", 'A' + i);
    }

    int error = clear_surface(source_target, source, SOURCE_SIZE, WHITE);
    if (error == 0)
        error = clear_surface(small_target, drawn, SIZE, WHITE);
    sceGxmFinish(render_context);
    const unsigned int source_alone = count_color(source, SOURCE_PIXELS, WHITE);
    const unsigned int drawn_alone = count_color(drawn, PIXELS, WHITE);

    unsigned int copied = 0, filled = 0;
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        error = clear_surface(source_target, source, SOURCE_SIZE, COPY_COLOR(round));
        const int copy
            = sceGxmTransferCopy(SIZE, SIZE, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE, FORMAT, LINEAR, (const void *)source,
                                 0, 0, SOURCE_SIZE * 4, FORMAT, LINEAR, (void *)texels[0], 0, 0, SIZE * 4, NULL,
                                 SCE_GXM_TRANSFER_FRAGMENT_SYNC, NULL);
        const int fill = sceGxmTransferFill(FILL_COLOR(round), FORMAT, (void *)texels[1], 0, 0, SIZE, SIZE, SIZE * 4,
                                            NULL, SCE_GXM_TRANSFER_FRAGMENT_SYNC, NULL);
        const int begin = begin_scene(small_target, drawn, SIZE);
        if (begin == 0) {
            render_textured_rect(program, &textures[0], 0, 0, SIZE / 2, SIZE, 0, 0, 0.5f, 1);
            render_textured_rect(program, &textures[1], SIZE / 2, 0, SIZE, SIZE, 0.5f, 0, 1, 1);
        }
        const int end = begin == 0 ? sceGxmEndScene(render_context, NULL, NULL) : begin;
        sceGxmFinish(render_context);
        const int finish = sceGxmTransferFinish();
        if (error == 0)
            error = copy < 0 ? copy : fill < 0 ? fill : end < 0 ? end : finish;
        copied += count_half(drawn, 0, COPY_COLOR(round));
        filled += count_half(drawn, SIZE / 2, FILL_COLOR(round));
    }
    PRINT("pixels of the source surface alone", source_alone);
    PRINT("pixels of the small surface alone", drawn_alone);
    PRINT("scenes and transfers", error);
    PRINT("pixels drawn with the copied color", copied);
    PRINT("pixels drawn with the filled color", filled);
    filled_surface('C', 1, small_target, program, drawn);
    filled_surface('D', 0, small_target, program, drawn);
    test_exit();
    return 0;
}
