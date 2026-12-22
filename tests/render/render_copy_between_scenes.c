// Checks that a copy between two scenes on the same surface gets the pixels of the first one. The surface
// is 64x64 pixels, A8B8G8R8 linear. The large surface is 1024x1024 pixels, A8B8G8R8 tiled. All memory is
// USER_RW_UNCACHE mapped for GPU reads and writes. The CPU reads both surfaces after a scene of their own
// first.
// A round has no wait between its steps, only the fragment transfer sync flags on the scenes and the
// transfer order them:
// - a scene clears the large surface, so that the other steps wait for a longer one
// - a scene clears the surface to one color
// - sceGxmTransferCopy copies the surface to memory that nothing used before
// - a scene clears the surface to another color
// Then sceGxmFinish and sceGxmTransferFinish return, and the test counts the copied pixels that hold the
// first color, and the pixels of the surface that hold the second. It runs 8 rounds and prints the sums.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define LARGE_SIZE 1024u
#define LARGE_PIXELS (LARGE_SIZE * LARGE_SIZE)
#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define ROUNDS 8
#define FIRST_COLOR(round) (0xFF000000u | ((round) + 1) * 0x10u)
#define SECOND_COLOR(round) (0xFF000000u | ((round) + 1) * 0x1000u)
#define WHITE 0xFFFFFFFFu
#define FORMAT SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR
#define LINEAR SCE_GXM_TRANSFER_LINEAR
#define TILED SCE_GXM_COLOR_SURFACE_TILED

// Clears a square surface at memory to color in a scene, without waiting for it. Returns the first error or 0.
static int clear_surface(SceGxmRenderTarget *target, volatile unsigned int *memory, SceGxmColorSurfaceType type,
                         unsigned int size, unsigned int color) {
    const float half = size / 2.0f;
    const float matrix[16] = {
        1.0f / half, 0, 0, 0, 0, -1.0f / half, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
    };
    SceGxmColorSurface surface;
    int result = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, type, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                        SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, size, size, size, (void *)memory);
    if (result < 0)
        return result;
    result = sceGxmBeginScene(render_context, SCE_GXM_SCENE_FRAGMENT_TRANSFER_SYNC, target, NULL, NULL, NULL, &surface,
                              NULL);
    if (result < 0)
        return result;
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, half, half, half, -half, 0.0f, 1.0f);
    render_set_transform(matrix);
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

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    SceGxmRenderTarget *large_target, *target;
    int created = render_create_target(LARGE_SIZE, LARGE_SIZE, &large_target);
    if (created >= 0)
        created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render targets", created);
    if (created < 0)
        test_exit();
    volatile unsigned int *large = surface_memory(LARGE_PIXELS * 4);
    volatile unsigned int *surface = surface_memory(PIXELS * 4);
    volatile unsigned int *copies = surface_memory(ROUNDS * PIXELS * 4);

    int error = clear_surface(large_target, large, TILED, LARGE_SIZE, WHITE);
    if (error == 0)
        error = clear_surface(target, surface, SCE_GXM_COLOR_SURFACE_LINEAR, SIZE, WHITE);
    sceGxmFinish(render_context);
    const unsigned int large_alone = count_color(large, LARGE_PIXELS, WHITE);
    const unsigned int surface_alone = count_color(surface, PIXELS, WHITE);

    unsigned int copied = 0, in_memory = 0;
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        volatile unsigned int *copy = copies + round * PIXELS;
        error = clear_surface(large_target, large, TILED, LARGE_SIZE, FIRST_COLOR(round));
        if (error == 0)
            error = clear_surface(target, surface, SCE_GXM_COLOR_SURFACE_LINEAR, SIZE, FIRST_COLOR(round));
        if (error == 0)
            error = sceGxmTransferCopy(SIZE, SIZE, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE, FORMAT, LINEAR,
                                       (const void *)surface, 0, 0, SIZE * 4, FORMAT, LINEAR, (void *)copy, 0, 0,
                                       SIZE * 4, NULL, SCE_GXM_TRANSFER_FRAGMENT_SYNC, NULL);
        if (error == 0)
            error = clear_surface(target, surface, SCE_GXM_COLOR_SURFACE_LINEAR, SIZE, SECOND_COLOR(round));
        sceGxmFinish(render_context);
        const int finish = sceGxmTransferFinish();
        if (error == 0)
            error = finish;
        copied += count_color(copy, PIXELS, FIRST_COLOR(round));
        in_memory += count_color(surface, PIXELS, SECOND_COLOR(round));
    }
    PRINT("pixels of the large surface alone", large_alone);
    PRINT("pixels of the surface alone", surface_alone);
    PRINT("scenes and transfers", error);
    PRINT("copied pixels of the first scene", copied);
    PRINT("pixels of the second scene in memory", in_memory);
    test_exit();
    return 0;
}
