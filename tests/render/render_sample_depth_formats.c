// Checks what a texture samples from depth that a scene stored, for each depth format with the texture format for it,
// and from a copy of the same bytes in other memory. S8D24 isn't one of them, since the shader takes four components
// and has no place for the 24 bits of an X8U24 texture.
// Every depth stencil surface is 64 by 64 samples with a stride of 64, linear or tiled, in USER_RW_UNCACHE memory that
// is new for each case, and has 16 blocks of 16 by 16 samples with a value of their own each. A scene with force store
// on draws the blocks. A second scene draws the depth 1:1 with point filtering over an A8B8G8R8 output, before the CPU
// reads it. Then the CPU copies the bytes of the depth to other memory, and a third scene draws the copy the same way.
// Block value v is a depth of about v / 255. Both bytes are v in D16, and the lowest byte is v in the formats with
// floats. So the red the shader gets is v, however it gets the bits. The scenes with a texture only write red.
// The test prints how many output pixels have the value of their block as red, at most 1 away, of 4096. The values of
// blocks next to each other are 13 apart or more.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define SAMPLES (SIZE * SIZE)
#define BLOCK 16
#define BLOCKS (SIZE / BLOCK)
// The depth, the stencil, the color surface of the first scene, the copy and the output
#define CASE_BYTES (5 * SAMPLES * 4)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static const struct {
    const char *name;
    SceGxmDepthStencilFormat format;
    SceGxmTextureFormat texture;
    // Of a sample in the depth memory
    int bytes;
    int stencil_apart;
} formats[] = {
    { "D16 as U16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16, SCE_GXM_TEXTURE_FORMAT_U16_R, 2, 0 },
    { "DF32 as F32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, SCE_GXM_TEXTURE_FORMAT_F32_R, 4, 0 },
    { "DF32_S8 as F32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8, SCE_GXM_TEXTURE_FORMAT_F32_R, 4, 1 },
    { "DF32M as F32M", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M, SCE_GXM_TEXTURE_FORMAT_F32M_R, 4, 0 },
    { "DF32M_S8 as F32M", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M_S8, SCE_GXM_TEXTURE_FORMAT_F32M_R, 4, 1 },
};

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_program, *red_program;

// The value of the block with sample (x, y). It is never 0.
static unsigned int block_value(int x, int y) {
    return 13 * (y / BLOCK * BLOCKS + x / BLOCK) + 20;
}

static float find_depth(SceGxmDepthStencilFormat format, unsigned int value) {
    // In the middle of the depths that D16 keeps as the same value
    if (format == SCE_GXM_DEPTH_STENCIL_FORMAT_D16)
        return ((value << 8 | value) + 0.5f) / 65536.0f;
    union {
        float depth;
        unsigned int word;
    } bits = { value / 255.0f };
    bits.word = (bits.word & ~0xFFu) | value;
    return bits.depth;
}

static int begin_scene(volatile void *memory, const SceGxmDepthStencilSurface *depth) {
    SceGxmColorSurface color;
    const int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                             SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                             SIZE, SIZE, (void *)memory);
    return error < 0 ? error : render_begin_surface(target, NULL, &color, depth, SIZE, SIZE);
}

static int draw_blocks(int index, int tiled, volatile unsigned char *memory, volatile unsigned char *stencil,
                       volatile unsigned char *color) {
    SceGxmDepthStencilSurface depth;
    int error = sceGxmDepthStencilSurfaceInit(&depth, formats[index].format,
                                              tiled ? SCE_GXM_DEPTH_STENCIL_SURFACE_TILED
                                                    : SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR,
                                              SIZE, (void *)memory,
                                              formats[index].stencil_apart ? (void *)stencil : NULL);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = begin_scene(color, &depth);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                              SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    for (int y = 0; y < SIZE; y += BLOCK) {
        for (int x = 0; x < SIZE; x += BLOCK) {
            const unsigned int value = block_value(x, y);
            sceGxmSetFrontStencilRef(render_context, value);
            render_rect(color_program, x, y, x + BLOCK, y + BLOCK, find_depth(formats[index].format, value),
                        0xFFFFFFFF);
        }
    }
    return render_end_surface();
}

static void sample(const char *layout, const char *source, int index, int tiled, const volatile unsigned char *memory,
                   volatile unsigned int *output) {
    for (int i = 0; i < SAMPLES; i++)
        output[i] = 0;
    SceGxmTexture texture;
    int error = tiled ? sceGxmTextureInitTiled(&texture, (const void *)memory, formats[index].texture, SIZE, SIZE, 0)
                      : sceGxmTextureInitLinear(&texture, (const void *)memory, formats[index].texture, SIZE, SIZE, 0);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = begin_scene(output, NULL);
    if (error == 0) {
        render_textured_rect(red_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
        error = render_end_surface();
    }
    if (error < 0) {
        PRINTF(error, "%s %s, %s: error", layout, formats[index].name, source);
        return;
    }
    int right = 0;
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            const unsigned int value = block_value(x, y), pixel = output[y * SIZE + x];
            right += pixel >= value - 1 && pixel <= value + 1;
        }
    }
    PRINTF(right, "%s %s, %s: right pixels", layout, formats[index].name, source);
}

static void run_case(int index, int tiled, volatile unsigned char *memory) {
    const char *layout = tiled ? "tiled" : "linear";
    volatile unsigned char *stencil = memory + SAMPLES * 4, *color = stencil + SAMPLES * 4;
    volatile unsigned char *copy = color + SAMPLES * 4;
    volatile unsigned int *output = (volatile unsigned int *)(copy + SAMPLES * 4);
    const int error = draw_blocks(index, tiled, memory, stencil, color);
    PRINTF(error, "%s %s: draw the blocks", layout, formats[index].name);
    if (error < 0)
        return;
    sample(layout, "surface", index, tiled, memory, output);
    for (int i = 0; i < SAMPLES * formats[index].bytes; i++)
        copy[i] = memory[i];
    sample(layout, "copy", index, tiled, copy, output);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    // The textures have one component, and the shader takes four
    static const SceGxmBlendInfo red_only
        = { SCE_GXM_COLOR_MASK_R,      SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FACTOR_ONE,
            SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO };
    color_program = render_color_program(NULL);
    red_program = render_texture_program(&red_only);
    PRINT("create the programs", color_program == NULL || red_program == NULL ? -1 : 0);
    int error = 0;
    volatile unsigned char *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                           2 * COUNT(formats) * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (created < 0 || color_program == NULL || red_program == NULL || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < 2 * COUNT(formats); i++)
        run_case(i % COUNT(formats), i >= COUNT(formats), memory + i * CASE_BYTES);
    test_exit();
    return 0;
}
