// Checks the pixels of a surface that is one pixel wider or higher than the one the scene before drew to at the
// same address, when nothing read that one before. Both are linear A8B8G8R8 with a stride of 24 pixels, in
// USER_RW_UNCACHE memory mapped for GPU reads and writes. The first is 16x16 pixels.
// A round uses memory that nothing used before. A scene clears the first surface to one color and the next clears
// the bigger one to another, with no wait between them. After sceGxmFinish the test counts the pixels of the
// bigger surface that hold the second color.
// The cases, of 8 rounds each, print the sums:
// - wider: the second surface is 17x16 pixels
// - higher: the second surface is 16x17 pixels
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 16u
#define STRIDE 24u
#define WORDS 1024u
#define ROUNDS 8
#define FIRST_COLOR(round) (0xFF000000u | ((round) + 1) * 0x10u)
#define SECOND_COLOR(round) (0xFF000000u | ((round) + 1) * 0x1000u)

static SceGxmRenderTarget *first_target;

// Clears a surface at memory to color in a scene, without waiting for it.
// Returns the first error or 0.
static int clear_surface(SceGxmRenderTarget *target, volatile unsigned int *memory, unsigned int width,
                         unsigned int height, unsigned int color) {
    const float half_width = width / 2.0f, half_height = height / 2.0f;
    const float matrix[16] = {
        1.0f / half_width, 0, 0, 0, 0, -1.0f / half_height, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
    };
    SceGxmColorSurface surface;
    int result = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                        SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width,
                                        height, STRIDE, (void *)memory);
    if (result < 0)
        return result;
    result = sceGxmBeginScene(render_context, 0, target, NULL, NULL, NULL, &surface, NULL);
    if (result < 0)
        return result;
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, half_width, half_width, half_height, -half_height, 0.0f, 1.0f);
    render_set_transform(matrix);
    render_clear(color);
    return sceGxmEndScene(render_context, NULL, NULL);
}

static void run_case(const char *name, unsigned int width, unsigned int height) {
    SceGxmRenderTarget *target;
    int error = render_create_target(width, height, &target);
    PRINTF(error, "%s: create the render target", name);
    if (error < 0)
        return;
    volatile unsigned int *memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, ROUNDS * WORDS * 4, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }

    unsigned int cleared = 0;
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        volatile unsigned int *words = memory + round * WORDS;
        error = clear_surface(first_target, words, SIZE, SIZE, FIRST_COLOR(round));
        if (error == 0)
            error = clear_surface(target, words, width, height, SECOND_COLOR(round));
        sceGxmFinish(render_context);
        for (unsigned int y = 0; y < height; y++) {
            for (unsigned int x = 0; x < width; x++)
                cleared += words[y * STRIDE + x] == SECOND_COLOR(round);
        }
    }
    PRINTF(error, "%s: scenes", name);
    PRINTF(cleared, "%s: pixels of the second color", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    const int created = render_create_target(SIZE, SIZE, &first_target);
    PRINT("create the first render target", created);
    if (created < 0)
        test_exit();

    run_case("wider", SIZE + 1, SIZE);
    run_case("higher", SIZE, SIZE + 1);
    test_exit();
    return 0;
}
