// Checks that a scene's pixels are the ones in memory, and the ones a texture samples, when a copy wrote to
// the same surface before the scene. Every surface is A8B8G8R8 linear in USER_RW_UNCACHE memory mapped
// for GPU reads and writes. The source surface is 1024x1024 pixels, the others are 64x64. The CPU reads the
// source surface after a scene of its own first.
// A round has no wait between its steps, only the fragment transfer sync flags on the scenes and the
// transfers order them. It uses two surfaces that nothing used before, A and B:
// - a scene clears the source surface to one color
// - sceGxmTransferCopy copies 64x64 pixels of it to A, and then to B
// - a scene clears A to another color, and one clears B to a third color
// - a scene draws B over the small surface
// Then sceGxmFinish and sceGxmTransferFinish return, and the test counts the pixels of A and of the small
// surface that hold the color of the scene. It runs 8 rounds and prints the sums.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SOURCE_SIZE 1024u
#define SOURCE_PIXELS (SOURCE_SIZE * SOURCE_SIZE)
#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define ROUNDS 8
#define COPY_COLOR(round) (0xFF000000u | ((round) + 1) * 0x10u)
#define A_COLOR(round) (0xFF000000u | ((round) + 1) * 0x1000u)
#define B_COLOR(round) (0xFF000000u | ((round) + 1) * 0x100000u)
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

static int copy_source(const volatile unsigned int *source, volatile unsigned int *memory) {
    return sceGxmTransferCopy(SIZE, SIZE, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE, FORMAT, LINEAR, (const void *)source, 0,
                              0, SOURCE_SIZE * 4, FORMAT, LINEAR, (void *)memory, 0, 0, SIZE * 4, NULL,
                              SCE_GXM_TRANSFER_FRAGMENT_SYNC, NULL);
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
    volatile unsigned int *surfaces = surface_memory(2 * ROUNDS * PIXELS * 4);

    int error = clear_surface(source_target, source, SOURCE_SIZE, WHITE);
    sceGxmFinish(render_context);
    const unsigned int source_alone = count_color(source, SOURCE_PIXELS, WHITE);

    unsigned int in_memory = 0, sampled = 0;
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        volatile unsigned int *a = surfaces + 2 * round * PIXELS;
        volatile unsigned int *b = a + PIXELS;
        SceGxmTexture texture;
        error = sceGxmTextureInitLinear(&texture, (const void *)b, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SIZE, SIZE, 0);
        if (error == 0)
            error = clear_surface(source_target, source, SOURCE_SIZE, COPY_COLOR(round));
        if (error == 0)
            error = copy_source(source, a);
        if (error == 0)
            error = copy_source(source, b);
        if (error == 0)
            error = clear_surface(small_target, a, SIZE, A_COLOR(round));
        if (error == 0)
            error = clear_surface(small_target, b, SIZE, B_COLOR(round));
        if (error == 0)
            error = begin_scene(small_target, drawn, SIZE);
        if (error == 0) {
            render_textured_rect(program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
            error = sceGxmEndScene(render_context, NULL, NULL);
        }
        sceGxmFinish(render_context);
        const int finish = sceGxmTransferFinish();
        if (error == 0)
            error = finish;
        in_memory += count_color(a, PIXELS, A_COLOR(round));
        sampled += count_color(drawn, PIXELS, B_COLOR(round));
    }
    PRINT("pixels of the source surface alone", source_alone);
    PRINT("scenes and transfers", error);
    PRINT("pixels of the scenes in memory", in_memory);
    PRINT("pixels of the scenes sampled", sampled);
    test_exit();
    return 0;
}
