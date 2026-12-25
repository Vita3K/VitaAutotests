// Checks what a texture samples from a depth or stencil surface when its layout or stride isn't the one of the surface.
// Every surface has 64 by 64 samples with a stride of 64, in USER_RW_UNCACHE memory of its own that nothing used
// before. A scene with force store on draws 64 blocks of 8 by 8 samples with a value each, and is waited for. A second
// scene draws the texture 1:1 with point filtering over an A8B8G8R8 output of 64 by 128 pixels, and only writes red.
// Block value v is a depth of about v / 255, whose bytes are all v in D16, and whose lowest byte is v in DF32, or a
// stencil of v. So the red the shader gets from it is v, however it gets 16 bits or a float.
// Texel (x, y) should be the sample at the place in memory that the layout of the texture gives it. The test prints how
// many output pixels have the value of the block of that sample, at most 1 away. The values are 3 apart or more.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define SAMPLES (SIZE * SIZE)
#define BLOCK 8
#define TILE 32
#define SIZE_BITS 6
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define OUTPUT_ROWS (2 * SIZE)
// The surface, the color surface of its scene, and the output
#define CASE_BYTES (4 * SAMPLES * 4)

typedef enum { LINEAR, TILED, SWIZZLED } layout;

typedef struct depth_format {
    const char *name;
    SceGxmDepthStencilFormat format;
    SceGxmTextureFormat texture;
    // Of a sample in memory
    int bytes;
} depth_format;

static const depth_format formats[] = {
    { "D16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16, SCE_GXM_TEXTURE_FORMAT_U16_R, 2 },
    { "DF32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, SCE_GXM_TEXTURE_FORMAT_F32_R, 4 },
    { "S8", SCE_GXM_DEPTH_STENCIL_FORMAT_S8, SCE_GXM_TEXTURE_FORMAT_U8_R, 1 },
};

typedef struct layout_case {
    const char *name;
    layout surface, texture;
    // Of the texture. Only linear ones have a stride, in samples.
    int width, height, stride;
} layout_case;

static const layout_case cases[] = {
    { "linear as tiled", LINEAR, TILED, 64, 64, 0 },
    { "linear as swizzled", LINEAR, SWIZZLED, 64, 64, 0 },
    { "tiled as linear", TILED, LINEAR, 64, 64, 64 },
    { "tiled as swizzled", TILED, SWIZZLED, 64, 64, 0 },
    { "linear with half the stride", LINEAR, LINEAR, 32, 128, 32 },
    { "linear with twice the stride", LINEAR, LINEAR, 64, 32, 128 },
    { "tiled with half the width", TILED, TILED, 32, 128, 0 },
};

static SceGxmRenderTarget *surface_target, *output_target;
static SceGxmFragmentProgram *color_program, *red_program;
// The value of the sample at each place in the memory of the surface
static unsigned char values[SAMPLES];

// Puts bit k of a coordinate at bit 2k
static int spread_bits(int coordinate) {
    int spread = 0;
    for (int bit = 0; bit < SIZE_BITS; bit++)
        spread |= (coordinate >> bit & 1) << (2 * bit);
    return spread;
}

// The place in memory of sample (x, y), in samples
static int find_place(layout layout, int width, int stride, int x, int y) {
    if (layout == TILED)
        return (y / TILE * (width / TILE) + x / TILE) * TILE * TILE + y % TILE * TILE + x % TILE;
    if (layout == SWIZZLED)
        return spread_bits(x) << 1 | spread_bits(y);
    return y * stride + x;
}

static unsigned int block_value(int x, int y) {
    return 3 * (y / BLOCK * (SIZE / BLOCK) + x / BLOCK) + 2;
}

static float find_depth(const depth_format *format, unsigned int value) {
    // In the middle of the depths that D16 keeps as the same value
    if (format->format == SCE_GXM_DEPTH_STENCIL_FORMAT_D16)
        return (value * 0x101 + 0.5f) / 65536.0f;
    union {
        float depth;
        unsigned int word;
    } bits = { value / 255.0f };
    bits.word = (bits.word & ~0xFFu) | value;
    return bits.depth;
}

static int begin_scene(SceGxmRenderTarget *target, int rows, volatile void *memory,
                       const SceGxmDepthStencilSurface *depth) {
    SceGxmColorSurface color;
    const int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                             SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                             SIZE, rows, SIZE, (void *)memory);
    return error < 0 ? error : render_begin_surface(target, NULL, &color, depth, SIZE, rows);
}

static int draw_blocks(const depth_format *format, layout layout, volatile unsigned char *memory) {
    const int stencil = format->format == SCE_GXM_DEPTH_STENCIL_FORMAT_S8;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmDepthStencilSurfaceInit(
        &depth, format->format,
        layout == TILED ? SCE_GXM_DEPTH_STENCIL_SURFACE_TILED : SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE,
        stencil ? NULL : (void *)memory, stencil ? (void *)memory : NULL);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = begin_scene(surface_target, SIZE, memory + SAMPLES * 4, &depth);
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
            render_rect(color_program, x, y, x + BLOCK, y + BLOCK, find_depth(format, value), 0xFFFFFFFF);
        }
    }
    return render_end_surface();
}

static int init_texture(SceGxmTexture *texture, const depth_format *format, const layout_case *test,
                        const volatile unsigned char *memory) {
    const void *data = (const void *)memory;
    int error;
    if (test->texture == TILED)
        error = sceGxmTextureInitTiled(texture, data, format->texture, test->width, test->height, 0);
    else if (test->texture == SWIZZLED)
        error = sceGxmTextureInitSwizzled(texture, data, format->texture, test->width, test->height, 0);
    else
        error = sceGxmTextureInitLinearStrided(texture, data, format->texture, test->width, test->height,
                                               test->stride * format->bytes);
    // A strided texture has no filter of its own for minification
    if (error == 0 && test->texture != LINEAR)
        error = sceGxmTextureSetMinFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT);
    return error < 0 ? error : sceGxmTextureSetMagFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT);
}

static int sample_texture(const layout_case *test, const SceGxmTexture *texture, volatile unsigned int *output) {
    for (int i = 0; i < SIZE * OUTPUT_ROWS; i++)
        output[i] = 0;
    const int error = begin_scene(output_target, OUTPUT_ROWS, output, NULL);
    if (error < 0)
        return error;
    render_textured_rect(red_program, texture, 0, 0, test->width, test->height, 0, 0, 1, 1);
    return render_end_surface();
}

static void run_case(const depth_format *format, const layout_case *test, volatile unsigned char *memory) {
    volatile unsigned int *output = (volatile unsigned int *)(memory + 2 * SAMPLES * 4);
    for (int y = 0; y < SIZE; y++)
        for (int x = 0; x < SIZE; x++)
            values[find_place(test->surface, SIZE, SIZE, x, y)] = block_value(x, y);

    SceGxmTexture texture;
    int error = init_texture(&texture, format, test, memory);
    if (error == 0)
        error = draw_blocks(format, test->surface, memory);
    if (error == 0)
        error = sample_texture(test, &texture, output);
    PRINTF(error, "%s, %s: scenes", format->name, test->name);
    if (error < 0)
        return;
    int right = 0;
    for (int y = 0; y < test->height; y++) {
        for (int x = 0; x < test->width; x++) {
            const unsigned int value = values[find_place(test->texture, test->width, test->stride, x, y)];
            const unsigned int pixel = output[y * SIZE + x];
            right += pixel >= value - 1 && pixel <= value + 1;
        }
    }
    PRINTF(right, "%s, %s: right pixels of %d", format->name, test->name, test->width * test->height);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int created = render_create_target(SIZE, SIZE, &surface_target);
    if (created == 0)
        created = render_create_target(SIZE, OUTPUT_ROWS, &output_target);
    PRINT("create the render targets", created);
    // The textures have one component, and the shader takes four
    static const SceGxmBlendInfo red_only
        = { SCE_GXM_COLOR_MASK_R,      SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FACTOR_ONE,
            SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO };
    color_program = render_color_program(NULL);
    red_program = render_texture_program(&red_only);
    PRINT("create the programs", color_program == NULL || red_program == NULL ? -1 : 0);
    int error = 0;
    volatile unsigned char *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                           COUNT(formats) * COUNT(cases) * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (created < 0 || color_program == NULL || red_program == NULL || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(formats); i++)
        for (unsigned int j = 0; j < COUNT(cases); j++)
            run_case(&formats[i], &cases[j], memory + (i * COUNT(cases) + j) * CASE_BYTES);
    test_exit();
    return 0;
}
