// Checks what textures sample from a part of a depth stencil surface, or all of it, when nothing read it before.
// Every depth stencil surface is 128 by 128 samples with a stride of 128, in USER_RW_UNCACHE memory, and has 64 blocks
// of 16 by 16 samples with a value of their own each. A scene with force store on draws the blocks. For each texture of
// the case, a scene that is waited for draws it 1:1 with point filtering over an A8B8G8R8 output. Then all of it
// happens again with other values in the same memory.
// Block value v is a depth of about v / 255, whose bytes are all v in D16, and whose lowest byte is v in DF32. So the
// red the shader gets from a texture with the format of the depth is v, however it gets 16 bits or a float. A U8U8 or
// U8U8U8U8 texture gives the lowest byte as red. With those the lowest byte of the depth is v and the highest 255 - v.
// The stencil is v. The texture scene writes only red.
// The textures are linear with the stride of the surface, or tiled. The last one of each case starts near the end of a
// row and is wider than the rest of it, so it goes on with the start of the next row. The test prints how many output
// pixels have the value of their block as red, at most 1 away. The values of blocks next to each other are 3 apart or
// more.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 128
#define SAMPLES (SIZE * SIZE)
#define BLOCK 16
#define BLOCKS (SIZE / BLOCK)
#define TILE 32
#define ROUNDS 2
#define MAX_TEXTURES 4
// The depth or stencil, the color surface of its scene, and the output
#define CASE_BYTES (3 * SAMPLES * 4)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

typedef struct part {
    int x, y, width, height;
} part;

typedef struct depth_case {
    const char *name;
    SceGxmDepthStencilFormat format;
    SceGxmDepthStencilSurfaceType layout;
    SceGxmTextureFormat texture;
    // Of a sample in memory
    int bytes;
    // The ones without a width aren't drawn
    part parts[MAX_TEXTURES];
} depth_case;

#define LINEAR SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR
#define TILED SCE_GXM_DEPTH_STENCIL_SURFACE_TILED
#define LINEAR_PARTS { { 48, 80, 32, 32 }, { 0, 64, 128, 64 }, { 0, 0, 128, 128 }, { 96, 24, 64, 32 } }
#define TILED_PARTS { { 64, 32, 32, 32 }, { 0, 64, 128, 64 }, { 0, 0, 128, 128 }, { 96, 32, 64, 32 } }

static const depth_case cases[] = {
    { "linear D16 as U16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16, LINEAR, SCE_GXM_TEXTURE_FORMAT_U16_R, 2, LINEAR_PARTS },
    { "linear D16 as U8U8", SCE_GXM_DEPTH_STENCIL_FORMAT_D16, LINEAR, SCE_GXM_TEXTURE_FORMAT_U8U8_GR, 2, LINEAR_PARTS },
    { "linear DF32 as F32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, LINEAR, SCE_GXM_TEXTURE_FORMAT_F32_R, 4, LINEAR_PARTS },
    { "linear S8D24 as U8U8U8U8", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, LINEAR, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 4,
      LINEAR_PARTS },
    { "linear S8 as U8", SCE_GXM_DEPTH_STENCIL_FORMAT_S8, LINEAR, SCE_GXM_TEXTURE_FORMAT_U8_R, 1, LINEAR_PARTS },
    { "tiled D16 as U16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16, TILED, SCE_GXM_TEXTURE_FORMAT_U16_R, 2, TILED_PARTS },
    { "tiled D16 as U8U8", SCE_GXM_DEPTH_STENCIL_FORMAT_D16, TILED, SCE_GXM_TEXTURE_FORMAT_U8U8_GR, 2, TILED_PARTS },
    { "tiled DF32 as F32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, TILED, SCE_GXM_TEXTURE_FORMAT_F32_R, 4, TILED_PARTS },
    { "tiled S8D24 as U8U8U8U8", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, TILED, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 4,
      TILED_PARTS },
    { "tiled S8 as U8", SCE_GXM_DEPTH_STENCIL_FORMAT_S8, TILED, SCE_GXM_TEXTURE_FORMAT_U8_R, 1, TILED_PARTS },
};

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_program, *red_program;

// The value of the block with sample (x, y). It is never 0.
static unsigned int block_value(int round, int x, int y) {
    const int block = y / BLOCK * BLOCKS + x / BLOCK;
    return 3 * (round == 0 ? block : BLOCKS * BLOCKS - 1 - block) + 2;
}

static float find_depth(const depth_case *test, unsigned int value) {
    const int raw = test->texture == SCE_GXM_TEXTURE_FORMAT_U8U8_GR
        || test->texture == SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR;
    const unsigned int high = raw ? 255 - value : value;
    // In the middle of the depths that D16 keeps as the same value
    if (test->format == SCE_GXM_DEPTH_STENCIL_FORMAT_D16)
        return ((high << 8 | value) + 0.5f) / 65536.0f;
    if (test->format == SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24)
        return (high << 16 | value) / 16777216.0f;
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

static int draw_blocks(const depth_case *test, int round, volatile unsigned char *memory) {
    const int stencil = test->format == SCE_GXM_DEPTH_STENCIL_FORMAT_S8;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmDepthStencilSurfaceInit(&depth, test->format, test->layout, SIZE,
                                              stencil ? NULL : (void *)memory, stencil ? (void *)memory : NULL);
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    error = begin_scene(memory + SAMPLES * 4, &depth);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                              SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    for (int y = 0; y < SIZE; y += BLOCK) {
        for (int x = 0; x < SIZE; x += BLOCK) {
            const unsigned int value = block_value(round, x, y);
            sceGxmSetFrontStencilRef(render_context, value);
            render_rect(color_program, x, y, x + BLOCK, y + BLOCK, find_depth(test, value),
                        0xFFFFFFFF);
        }
    }
    return render_end_surface();
}

static int init_texture(SceGxmTexture *texture, const depth_case *test, const part *part,
                        const volatile unsigned char *memory) {
    int error;
    if (test->layout == LINEAR) {
        const void *data = (const void *)(memory + (part->y * SIZE + part->x) * test->bytes);
        error = sceGxmTextureInitLinearStrided(texture, data, test->texture, part->width, part->height,
                                               SIZE * test->bytes);
    } else {
        const int tile = part->y / TILE * (SIZE / TILE) + part->x / TILE;
        error = sceGxmTextureInitTiled(texture, (const void *)(memory + tile * TILE * TILE * test->bytes),
                                       test->texture, part->width, part->height, 0);
        // A strided texture has no filter of its own for minification
        if (error == 0)
            error = sceGxmTextureSetMinFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT);
    }
    return error < 0 ? error : sceGxmTextureSetMagFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT);
}

static void sample_part(const depth_case *test, int round, const part *part, volatile unsigned char *memory) {
    volatile unsigned int *output = (volatile unsigned int *)(memory + 2 * SAMPLES * 4);
    for (int i = 0; i < SAMPLES; i++)
        output[i] = 0;
    SceGxmTexture texture;
    int error = init_texture(&texture, test, part, memory);
    if (error == 0)
        error = begin_scene(output, NULL);
    if (error == 0) {
        render_textured_rect(red_program, &texture, 0, 0, part->width, part->height, 0, 0, 1, 1);
        error = render_end_surface();
    }
    if (error < 0) {
        PRINTF(error, "%s, round %d, %dx%d at (%d, %d): error", test->name, round, part->width, part->height, part->x,
               part->y);
        return;
    }
    int right = 0;
    for (int y = 0; y < part->height; y++) {
        for (int x = 0; x < part->width; x++) {
            // Past the end of a row is the next row of samples or of tiles
            const int column = part->x + x, next_row = column / SIZE * (test->layout == LINEAR ? 1 : TILE);
            const unsigned int value = block_value(round, column % SIZE, part->y + y + next_row);
            const unsigned int pixel = output[y * SIZE + x];
            right += pixel >= value - 1 && pixel <= value + 1;
        }
    }
    PRINTF(right, "%s, round %d, %dx%d at (%d, %d): right pixels", test->name, round, part->width, part->height,
           part->x, part->y);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    // Some of the textures have one component, and the shader takes four
    static const SceGxmBlendInfo red_only
        = { SCE_GXM_COLOR_MASK_R,      SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FACTOR_ONE,
            SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO };
    color_program = render_color_program(NULL);
    red_program = render_texture_program(&red_only);
    PRINT("create the programs", color_program == NULL || red_program == NULL ? -1 : 0);
    int error = 0;
    volatile unsigned char *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, COUNT(cases) * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (created < 0 || color_program == NULL || red_program == NULL || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(cases); i++) {
        for (int round = 0; round < ROUNDS; round++) {
            error = draw_blocks(&cases[i], round, memory + i * CASE_BYTES);
            PRINTF(error, "%s, round %d: draw the blocks", cases[i].name, round);
            if (error < 0)
                break;
            for (int j = 0; j < MAX_TEXTURES; j++)
                sample_part(&cases[i], round, &cases[i].parts[j], memory + i * CASE_BYTES);
        }
    }
    test_exit();
    return 0;
}
