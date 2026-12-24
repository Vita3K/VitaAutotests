// Checks what a texture samples from memory that a color surface, a depth surface and a transfer wrote to in this
// order.
//
// Each case uses new USER_RW_UNCACHE memory, which nothing reads before the texture does. A scene draws red over all of
// a linear A8B8G8R8 surface of 64 by 64 pixels. Another scene draws at depth 0.5 over all of a linear DF32 depth
// surface of the same size in the same memory, with force store on and a color surface in other memory. Then a transfer
// writes green to all of that memory. Each is waited for before the next one starts. The memory is drawn as an A8B8G8R8
// texture 1:1 with point filtering, over a linear A8B8G8R8 output that starts with other values. The cases:
// - "no transfer": the last scene draws red to the color surface instead of the transfer
// - "fill", "copy": a fill, or a copy of a linear image, both with 4 byte pixels
// - "copy of 16 byte pixels": the same copy with a quarter of the columns
// - "fill without color", "copy without color": without the scene that draws red
// - "fill of the first half", "copy of the first half": the transfer and the texture only have the first 32 rows
// - "two fills", "two copies": a transfer to the first 32 rows, then one to the other 32
// - "two fills, texture of the first half": the same fills, but the texture only has the first 32 rows
// - "two fills, scene between": the same fills, with a scene on the other color surface between them
// The test prints how many output pixels are red and how many are green.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define PIXELS (SIZE * SIZE)
// The shared memory, the color surface of the depth scene, the source of the copy and the output
#define CASE_SURFACES 4
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLACK 0xFF000000u

typedef enum { NO_TRANSFER, FILL, COPY, COPY_RAW128 } transfer_kind;
static const struct {
    const char *name;
    transfer_kind kind;
    int without_color;
    // They write one part of this many rows after the other
    int transfers, transfer_rows;
    int texture_rows;
    int scene_between;
} cases[] = {
    { "no transfer", NO_TRANSFER, 0, 1, SIZE, SIZE, 0 },
    { "fill", FILL, 0, 1, SIZE, SIZE, 0 },
    { "copy", COPY, 0, 1, SIZE, SIZE, 0 },
    { "copy of 16 byte pixels", COPY_RAW128, 0, 1, SIZE, SIZE, 0 },
    { "fill without color", FILL, 1, 1, SIZE, SIZE, 0 },
    { "copy without color", COPY, 1, 1, SIZE, SIZE, 0 },
    { "fill of the first half", FILL, 0, 1, SIZE / 2, SIZE / 2, 0 },
    { "copy of the first half", COPY, 0, 1, SIZE / 2, SIZE / 2, 0 },
    { "two fills", FILL, 0, 2, SIZE / 2, SIZE, 0 },
    { "two copies", COPY, 0, 2, SIZE / 2, SIZE, 0 },
    { "two fills, texture of the first half", FILL, 0, 2, SIZE / 2, SIZE / 2, 0 },
    { "two fills, scene between", FILL, 0, 2, SIZE / 2, SIZE, 1 },
};
#define CASE_COUNT (int)(sizeof(cases) / sizeof(cases[0]))

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_program, *texture_program;

static int init_color(SceGxmColorSurface *surface, volatile unsigned int *pixels) {
    return sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                  SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                  SIZE, (void *)pixels);
}

// Draws color over all of a color surface at pixels, at depth 0.5, and waits for the GPU
static int color_scene(volatile unsigned int *pixels, const SceGxmDepthStencilSurface *depth, unsigned int color) {
    SceGxmColorSurface surface;
    int error = init_color(&surface, pixels);
    if (error == 0)
        error = render_begin_surface(target, NULL, &surface, depth, SIZE, SIZE);
    if (error < 0)
        return error;
    if (depth != NULL)
        sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    render_rect(color_program, 0, 0, SIZE, SIZE, 0.5f, color);
    return render_end_surface();
}

static int depth_scene(volatile unsigned int *shared, volatile unsigned int *color) {
    SceGxmDepthStencilSurface depth;
    const int error = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                                    SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, (void *)shared, NULL);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    return color_scene(color, &depth, BLACK);
}

static int transfer(transfer_kind kind, int first_row, int rows, volatile unsigned int *shared,
                    volatile unsigned int *source) {
    const SceGxmTransferFormat format
        = kind == COPY_RAW128 ? SCE_GXM_TRANSFER_FORMAT_RAW128 : SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR;
    int error;
    if (kind == FILL)
        error = sceGxmTransferFill(GREEN, SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR, (void *)shared, 0, first_row, SIZE,
                                   rows, SIZE * 4, NULL, 0, NULL);
    else
        error = sceGxmTransferCopy(kind == COPY_RAW128 ? SIZE / 4 : SIZE, rows, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE,
                                   format, SCE_GXM_TRANSFER_LINEAR, (const void *)source, 0, 0, SIZE * 4, format,
                                   SCE_GXM_TRANSFER_LINEAR, (void *)shared, 0, first_row, SIZE * 4, NULL, 0, NULL);
    return error == 0 ? sceGxmTransferFinish() : error;
}

static int sample_scene(int rows, volatile unsigned int *shared, volatile unsigned int *output_pixels) {
    SceGxmTexture texture;
    SceGxmColorSurface output;
    int error = sceGxmTextureInitLinear(&texture, (const void *)shared, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, SIZE, rows, 0);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = init_color(&output, output_pixels);
    if (error == 0)
        error = render_begin_surface(target, NULL, &output, NULL, SIZE, SIZE);
    if (error < 0)
        return error;
    render_textured_rect(texture_program, &texture, 0, 0, SIZE, rows, 0, 0, 1, 1);
    return render_end_surface();
}

static void run_case(int index, volatile unsigned int *shared) {
    const char *name = cases[index].name;
    const transfer_kind kind = cases[index].kind;
    volatile unsigned int *color = shared + PIXELS, *source = color + PIXELS, *output = source + PIXELS;
    for (int i = 0; i < PIXELS; i++) {
        source[i] = GREEN;
        output[i] = 0x11;
    }

    int error = cases[index].without_color ? 0 : color_scene(shared, NULL, RED);
    if (error == 0)
        error = depth_scene(shared, color);
    if (error == 0 && kind == NO_TRANSFER)
        error = color_scene(shared, NULL, RED);
    for (int i = 0; error == 0 && kind != NO_TRANSFER && i < cases[index].transfers; i++) {
        if (i > 0 && cases[index].scene_between)
            error = color_scene(color, NULL, BLACK);
        if (error == 0)
            error = transfer(kind, i * cases[index].transfer_rows, cases[index].transfer_rows, shared, source);
    }
    if (error == 0)
        error = sample_scene(cases[index].texture_rows, shared, output);
    PRINTF(error, "%s: scenes", name);
    if (error < 0)
        return;

    int red = 0, green = 0;
    for (int i = 0; i < PIXELS; i++) {
        red += output[i] == RED;
        green += output[i] == GREEN;
    }
    PRINTF(red, "%s: red pixels", name);
    PRINTF(green, "%s: green pixels", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          CASE_COUNT * CASE_SURFACES * PIXELS * 4, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    color_program = render_color_program(NULL);
    texture_program = render_texture_program(NULL);
    PRINT("create the programs", color_program == NULL || texture_program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || color_program == NULL || texture_program == NULL)
        test_exit();

    for (int i = 0; i < CASE_COUNT; i++)
        run_case(i, memory + i * CASE_SURFACES * PIXELS);
    test_exit();
    return 0;
}
