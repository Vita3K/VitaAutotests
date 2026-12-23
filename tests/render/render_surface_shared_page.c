// Checks that a surface's pixels are in memory for the CPU's first read of it when the GPU used the memory right
// next to it, in the same 4 KiB page. Both surfaces are 64x60 pixels, A8B8G8R8 linear, so the first ends inside a
// page and the second starts right after it. They are in USER_RW_UNCACHE memory mapped for GPU reads and writes.
// A round uses memory that nothing used before. A scene clears a surface to its color, and the test waits with
// sceGxmFinish, and with sceGxmTransferFinish after a transfer, before the CPU reads. Then it counts the pixels of
// the second surface that hold its color, and then those of the first one.
// The cases run 8 rounds each and print the sums:
// - copy: a scene on each surface, then a transfer copies the first one somewhere else
// - fill: a scene on each surface, then a transfer fills 64 pixels right after the second one
// - read before: a scene on the first surface and a CPU read of it, then a scene on the first and one on the second
// - read before, other order: the same, but the last scene is the one on the first surface
// - in a texture: a 64x256 texture has both surfaces in it, 64x16 pixels each and 32 KiB apart. A scene on another
//   surface draws the texture, then come a scene on each surface and a transfer that copies the first one somewhere
//   else
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 64u
#define HEIGHT 60u
#define PIXELS (WIDTH * HEIGHT)
// Both surfaces with the pixels the fill writes, and the copy, in 16 KiB each
#define COPY_WORDS (8 * 1024u)
#define ROUND_WORDS (12 * 1024u)
#define ROUNDS 8
#define FIRST_COLOR(round) (0xFF000000u | ((round) + 1) * 0x100u)
#define SECOND_COLOR(round) (0xFF000000u | ((round) + 1) * 0x10000u)
#define FORMAT SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR
#define LINEAR SCE_GXM_TRANSFER_LINEAR

enum use { USE_COPY, USE_FILL, USE_READ, USE_READ_REVERSED };

#define PART_HEIGHT 16u
#define PART_PIXELS (WIDTH * PART_HEIGHT)
#define TEXTURE_HEIGHT 256u
// The texture, the other surface and the copy
#define TEXTURE_ROUND_WORDS (WIDTH * TEXTURE_HEIGHT + 4 * PART_PIXELS)

static SceGxmRenderTarget *target;
static const float identity[16] = {
    1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1,
};

// Starts a scene on a surface at pixels. Returns the first error or 0.
static int begin_surface(SceGxmRenderTarget *surface_target, volatile unsigned int *pixels, unsigned int height) {
    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH,
                                       height, WIDTH, (void *)pixels);
    if (error == 0)
        error = sceGxmBeginScene(render_context, 0, surface_target, NULL, NULL, NULL, &surface, NULL);
    if (error != 0)
        return error;
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, WIDTH / 2.0f, WIDTH / 2.0f, height / 2.0f, -(height / 2.0f), 0.0f, 1.0f);
    return 0;
}

static int clear_surface(SceGxmRenderTarget *surface_target, volatile unsigned int *pixels, unsigned int height,
                         unsigned int color) {
    const int error = begin_surface(surface_target, pixels, height);
    if (error != 0)
        return error;
    render_clear(color);
    return sceGxmEndScene(render_context, NULL, NULL);
}

static void run_case(const char *name, enum use use) {
    int error = 0;
    volatile unsigned int *memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, ROUNDS * ROUND_WORDS * 4, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }

    unsigned int first_pixels = 0, second_pixels = 0, first_words = 0;
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        volatile unsigned int *first = memory + round * ROUND_WORDS;
        volatile unsigned int *second = first + PIXELS;
        if (use == USE_READ || use == USE_READ_REVERSED) {
            error = clear_surface(target, first, HEIGHT, SECOND_COLOR(round));
            sceGxmFinish(render_context);
            first_words += first[0] == SECOND_COLOR(round);
        }
        if (error == 0 && use == USE_READ_REVERSED)
            error = clear_surface(target, second, HEIGHT, SECOND_COLOR(round));
        if (error == 0)
            error = clear_surface(target, first, HEIGHT, FIRST_COLOR(round));
        if (error == 0 && use != USE_READ_REVERSED)
            error = clear_surface(target, second, HEIGHT, SECOND_COLOR(round));
        sceGxmFinish(render_context);

        if (error == 0 && use == USE_COPY)
            error = sceGxmTransferCopy(WIDTH, HEIGHT, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE, FORMAT, LINEAR,
                                       (const void *)first, 0, 0, WIDTH * 4, FORMAT, LINEAR,
                                       (void *)(first + COPY_WORDS), 0, 0, WIDTH * 4, NULL, 0, NULL);
        if (error == 0 && use == USE_FILL)
            error = sceGxmTransferFill(FIRST_COLOR(round), FORMAT, (void *)(second + PIXELS), 0, 0, WIDTH, 1, WIDTH * 4,
                                       NULL, 0, NULL);
        sceGxmTransferFinish();

        for (unsigned int i = 0; i < PIXELS; i++)
            second_pixels += second[i] == SECOND_COLOR(round);
        for (unsigned int i = 0; i < PIXELS; i++)
            first_pixels += first[i] == FIRST_COLOR(round);
    }
    PRINTF(error, "%s: scenes and transfers", name);
    if (use == USE_READ || use == USE_READ_REVERSED)
        PRINTF(first_words, "%s: right words in the first read", name);
    PRINTF(second_pixels, "%s: pixels of the second surface", name);
    PRINTF(first_pixels, "%s: pixels of the first surface", name);
}

// Runs the case where one texture holds both surfaces
static void run_texture_case(const char *name, SceGxmRenderTarget *part_target) {
    int error = 0;
    volatile unsigned int *memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, ROUNDS * TEXTURE_ROUND_WORDS * 4, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }
    SceGxmFragmentProgram *sample = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    if (sample == NULL) {
        PRINTF(error, "%s: program", name);
        return;
    }

    unsigned int first_pixels = 0, second_pixels = 0;
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        volatile unsigned int *texels = memory + round * TEXTURE_ROUND_WORDS;
        volatile unsigned int *first = texels + PART_PIXELS;
        volatile unsigned int *second = first + 8 * PART_PIXELS;
        volatile unsigned int *other = texels + WIDTH * TEXTURE_HEIGHT;
        SceGxmTexture texture;
        error = sceGxmTextureInitLinear(&texture, (const void *)texels, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, WIDTH,
                                        TEXTURE_HEIGHT, 0);
        if (error == 0)
            error = begin_surface(part_target, other, PART_HEIGHT);
        if (error == 0) {
            render_set_transform(identity);
            render_textured_rect(sample, &texture, -1, 1, 1, -1, 0, 0, 1, 1);
            error = sceGxmEndScene(render_context, NULL, NULL);
        }
        sceGxmFinish(render_context);
        if (error == 0)
            error = clear_surface(part_target, first, PART_HEIGHT, FIRST_COLOR(round));
        if (error == 0)
            error = clear_surface(part_target, second, PART_HEIGHT, SECOND_COLOR(round));
        sceGxmFinish(render_context);
        if (error == 0)
            error = sceGxmTransferCopy(WIDTH, PART_HEIGHT, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE, FORMAT, LINEAR,
                                       (const void *)first, 0, 0, WIDTH * 4, FORMAT, LINEAR,
                                       (void *)(other + PART_PIXELS), 0, 0, WIDTH * 4, NULL, 0, NULL);
        sceGxmTransferFinish();
        for (unsigned int i = 0; i < PART_PIXELS; i++)
            second_pixels += second[i] == SECOND_COLOR(round);
        for (unsigned int i = 0; i < PART_PIXELS; i++)
            first_pixels += first[i] == FIRST_COLOR(round);
    }
    PRINTF(error, "%s: scenes and transfers", name);
    PRINTF(second_pixels, "%s: pixels of the second surface", name);
    PRINTF(first_pixels, "%s: pixels of the first surface", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    if (created < 0)
        test_exit();

    run_case("copy", USE_COPY);
    run_case("fill", USE_FILL);
    run_case("read before", USE_READ);
    run_case("read before, other order", USE_READ_REVERSED);

    SceGxmRenderTarget *part_target = NULL;
    const int part_created = render_create_target(WIDTH, PART_HEIGHT, &part_target);
    PRINT("create the smaller render target", part_created);
    if (part_created == 0)
        run_texture_case("in a texture", part_target);
    test_exit();
    return 0;
}
