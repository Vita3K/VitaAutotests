// Checks what a texture samples from memory that a color surface and a stencil surface share, when a scene wrote to
// each of them one after the other. Each case uses new memory that holds three surfaces of 64 by 64 pixels: the shared
// one, an A8B8G8R8 color surface for the stencil scene, and an A8B8G8R8 output. The shared one is a U8_R color surface
// and an S8 stencil surface with force store on. All are linear.
// A color scene clears the shared surface to 0 or 0xFF. A stencil scene draws a rectangle over all of it that replaces
// the stencil with 0 or 0xFF. Every scene is waited for before the next one starts. The last scene draws the shared
// memory as a U8 texture, with point filtering, 1 to 1, over the output. It writes red only, since the shader takes
// four components and a texture of this format gives it one.
// The test prints how many output pixels and how many bytes of the shared memory hold the value written last. The
// cases are color then stencil and stencil then color, each with 0xFF then 0 and with 0 then 0xFF.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define PIXELS (SIZE * SIZE)
// Room for one surface of 4 byte pixels, the most any surface of a case takes
#define SURFACE_BYTES (PIXELS * 4)
#define CASE_BYTES (3 * SURFACE_BYTES)
#define BLACK 0xFF000000u

typedef struct scene_order {
    const char *name;
    int stencil_first;
    unsigned int color_value;
    unsigned int stencil_value;
} scene_order;

static const scene_order orders[] = {
    { "color then stencil, 0xFF then 0", 0, 0xFF, 0 },
    { "stencil then color, 0xFF then 0", 1, 0, 0xFF },
    { "color then stencil, 0 then 0xFF", 0, 0, 0xFF },
    { "stencil then color, 0 then 0xFF", 1, 0xFF, 0 },
};
#define ORDER_COUNT (sizeof(orders) / sizeof(orders[0]))

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_program, *texture_program;

// Sets up a linear color surface of format, 64 by 64 pixels, at memory
static int init_color(SceGxmColorSurface *surface, SceGxmColorFormat format, volatile unsigned char *memory) {
    return sceGxmColorSurfaceInit(surface, format, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                  SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE, (void *)memory);
}

// Clears color to value in a scene that is waited for. Returns the first error or 0.
static int color_scene(const SceGxmColorSurface *color, unsigned int value) {
    const int begin = render_begin_surface(target, NULL, color, NULL, SIZE, SIZE);
    if (begin < 0)
        return begin;
    render_clear(BLACK | value);
    return render_end_surface();
}

// Replaces all of stencil with value, in a scene on scratch that is waited for. Returns the first error or 0.
static int stencil_scene(const SceGxmColorSurface *scratch, const SceGxmDepthStencilSurface *stencil,
                         unsigned int value) {
    const int begin = render_begin_surface(target, NULL, scratch, stencil, SIZE, SIZE);
    if (begin < 0)
        return begin;
    sceGxmSetFrontStencilRef(render_context, value);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                              SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    render_rect(color_program, 0, 0, SIZE, SIZE, 0.5f, BLACK);
    return render_end_surface();
}

// Draws texture over all of output, one to one, in a scene that is waited for. Returns the first error or 0.
static int sample_scene(const SceGxmTexture *texture, const SceGxmColorSurface *output) {
    const int begin = render_begin_surface(target, NULL, output, NULL, SIZE, SIZE);
    if (begin < 0)
        return begin;
    render_textured_rect(texture_program, texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
    return render_end_surface();
}

// Runs one case in the memory of its shared surface, scratch surface and output
static void run_case(const scene_order *order, volatile unsigned char *memory) {
    volatile unsigned int *output_pixels = (volatile unsigned int *)(memory + 2 * SURFACE_BYTES);
    SceGxmColorSurface color, scratch, output;
    SceGxmDepthStencilSurface stencil;
    SceGxmTexture texture;
    int error = init_color(&color, SCE_GXM_COLOR_FORMAT_U8_R, memory);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&stencil, SCE_GXM_DEPTH_STENCIL_FORMAT_S8,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, NULL, (void *)memory);
    if (error == 0)
        error = init_color(&scratch, SCE_GXM_COLOR_FORMAT_A8B8G8R8, memory + SURFACE_BYTES);
    if (error == 0)
        error = init_color(&output, SCE_GXM_COLOR_FORMAT_A8B8G8R8, memory + 2 * SURFACE_BYTES);
    if (error == 0)
        error = sceGxmTextureInitLinear(&texture, (const void *)memory, SCE_GXM_TEXTURE_FORMAT_U8_R, SIZE, SIZE, 0);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    PRINTF(error, "%s: set up the surfaces", order->name);
    if (error < 0)
        return;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&stencil, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);

    if (order->stencil_first)
        error = stencil_scene(&scratch, &stencil, order->stencil_value);
    if (error == 0)
        error = color_scene(&color, order->color_value);
    if (error == 0 && !order->stencil_first)
        error = stencil_scene(&scratch, &stencil, order->stencil_value);
    // The draw only writes the red component, so the output gets another red and zeros in the others first
    const unsigned int last = order->stencil_first ? order->color_value : order->stencil_value;
    for (unsigned int i = 0; i < PIXELS; i++)
        output_pixels[i] = last ^ 0xFF;
    if (error == 0)
        error = sample_scene(&texture, &output);
    PRINTF(error, "%s: scenes", order->name);
    if (error < 0)
        return;

    unsigned int drawn = 0, bytes = 0;
    for (unsigned int i = 0; i < PIXELS; i++) {
        drawn += output_pixels[i] == last;
        bytes += memory[i] == last;
    }
    PRINTF(drawn, "%s: output pixels of the last value", order->name);
    PRINTF(bytes, "%s: bytes in memory of the last value", order->name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned char *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, ORDER_COUNT * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    if (memory == NULL || created < 0)
        test_exit();
    color_program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("make the color program", error);
    static const SceGxmBlendInfo red_only
        = { SCE_GXM_COLOR_MASK_R,      SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FACTOR_ONE,
            SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO };
    texture_program = render_texture_program_output(&red_only, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("make the texture program", error);
    if (color_program == NULL || texture_program == NULL)
        test_exit();

    for (unsigned int i = 0; i < ORDER_COUNT; i++)
        run_case(&orders[i], memory + i * CASE_BYTES);
    test_exit();
    return 0;
}
