// Checks what a scene samples from memory that is part of its own color or stencil surface, but that it doesn't draw to
// and that another surface was drawn to before.
//
// Everything is linear, in USER_RW_UNCACHE memory, new for each case, and nothing reads it before the texture does.
// Each scene is waited for:
// - "color": black over a 64x64 A8B8G8R8 surface in the last 64 rows of a 64x128 one, red over the larger one, green
//   over the smaller one, then a scene on the larger one draws the last 32 rows as a texture to its first 32 rows. The
//   test prints how many pixels of the first 32 rows are red and green in memory.
// - "color, whole texture": the same, but the texture has all of the larger surface and only its last 32 rows are drawn
// - "stencil": 0xC0 in a 64x128 S8 stencil surface, 0x40 in a U8_R surface in the same memory, then a scene with that
//   stencil surface and an A8B8G8R8 surface in other memory draws the last 32 rows as a U8 texture to its first 32
//   rows, and replaces the stencil there with 0x80. Both stencil scenes have force store on. The test prints how many
//   pixels of the color surface have each value.
// The rows that are drawn and sampled are not in tiles next to each other, since a draw can store the tiles it ends at.
// Textures are drawn 1:1 with point filtering. A U8 texture only writes red, over pixels that start as 0x11.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 64
#define ROWS 128
#define HALF_ROWS (ROWS / 2)
// What the last scene draws and samples
#define PART_ROWS 32
#define PART_PIXELS (WIDTH * PART_ROWS)
#define LAST_PIXELS (WIDTH * (ROWS - PART_ROWS))
#define SURFACE_BYTES (WIDTH * ROWS * 4)
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLACK 0xFF000000u

static SceGxmRenderTarget *target, *half_target;
static SceGxmFragmentProgram *color_program, *texture_program, *red_program;

static int init_color(SceGxmColorSurface *surface, SceGxmColorFormat format, int rows, volatile unsigned char *memory) {
    return sceGxmColorSurfaceInit(surface, format, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                  SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH, rows, WIDTH, (void *)memory);
}

static int init_texture(SceGxmTexture *texture, SceGxmTextureFormat format, int rows, volatile unsigned char *memory) {
    int error = sceGxmTextureInitLinear(texture, (const void *)memory, format, WIDTH, rows, 0);
    if (error == 0)
        error = sceGxmTextureSetMinFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmTextureSetMagFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT);
    return error;
}

static void replace_stencil(unsigned int value) {
    sceGxmSetFrontStencilRef(render_context, value);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                              SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
}

// Draws color over all of a surface. Returns the first error or 0.
static int color_scene(const SceGxmColorSurface *surface, int rows, unsigned int color) {
    const int begin = render_begin_surface(rows == ROWS ? target : half_target, NULL, surface, NULL, WIDTH, rows);
    if (begin < 0)
        return begin;
    render_rect(color_program, 0, 0, WIDTH, rows, 0.5f, color);
    return render_end_surface();
}

static int count_words(volatile unsigned int *words, unsigned int value) {
    int count = 0;
    for (int i = 0; i < PART_PIXELS; i++)
        count += words[i] == value;
    return count;
}

static void color_case(const char *name, int whole_texture, volatile unsigned char *memory) {
    SceGxmColorSurface whole, half;
    SceGxmTexture texture;
    int error = init_color(&whole, SCE_GXM_COLOR_FORMAT_A8B8G8R8, ROWS, memory);
    if (error == 0)
        error = init_color(&half, SCE_GXM_COLOR_FORMAT_A8B8G8R8, HALF_ROWS, memory + SURFACE_BYTES / 2);
    if (error == 0)
        error = init_texture(&texture, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, whole_texture ? ROWS : PART_ROWS,
                             whole_texture ? memory : memory + LAST_PIXELS * 4);
    // The smaller surface is used first too, so the renderer knows both before the last scenes
    if (error == 0)
        error = color_scene(&half, HALF_ROWS, BLACK);
    if (error == 0)
        error = color_scene(&whole, ROWS, RED);
    if (error == 0)
        error = color_scene(&half, HALF_ROWS, GREEN);
    if (error == 0)
        error = render_begin_surface(target, NULL, &whole, NULL, WIDTH, ROWS);
    if (error == 0) {
        render_textured_rect(texture_program, &texture, 0, 0, WIDTH, PART_ROWS, 0,
                             whole_texture ? (float)(ROWS - PART_ROWS) / ROWS : 0, 1, 1);
        error = render_end_surface();
    }
    PRINTF(error, "%s: scenes", name);
    if (error < 0)
        return;
    volatile unsigned int *words = (volatile unsigned int *)memory;
    PRINTF(count_words(words, RED), "%s: red pixels in the first rows", name);
    PRINTF(count_words(words, GREEN), "%s: green pixels in the first rows", name);
}

static void stencil_case(volatile unsigned char *memory) {
    volatile unsigned int *output_pixels = (volatile unsigned int *)(memory + SURFACE_BYTES);
    SceGxmColorSurface shared, unused, output;
    SceGxmDepthStencilSurface stencil;
    SceGxmTexture texture;
    int error = init_color(&shared, SCE_GXM_COLOR_FORMAT_U8_R, ROWS, memory);
    if (error == 0)
        error = init_color(&output, SCE_GXM_COLOR_FORMAT_A8B8G8R8, ROWS, memory + SURFACE_BYTES);
    if (error == 0)
        error = init_color(&unused, SCE_GXM_COLOR_FORMAT_A8B8G8R8, ROWS, memory + 2 * SURFACE_BYTES);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(&stencil, SCE_GXM_DEPTH_STENCIL_FORMAT_S8,
                                              SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, WIDTH, NULL, (void *)memory);
    if (error == 0)
        error = init_texture(&texture, SCE_GXM_TEXTURE_FORMAT_U8_R, PART_ROWS, memory + LAST_PIXELS);
    if (error == 0) {
        sceGxmDepthStencilSurfaceSetForceStoreMode(&stencil, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
        error = render_begin_surface(target, NULL, &unused, &stencil, WIDTH, ROWS);
    }
    if (error == 0) {
        replace_stencil(0xC0);
        render_rect(color_program, 0, 0, WIDTH, ROWS, 0.5f, BLACK);
        error = render_end_surface();
    }
    if (error == 0)
        error = color_scene(&shared, ROWS, BLACK | 0x40);
    for (int i = 0; i < WIDTH * ROWS; i++)
        output_pixels[i] = 0x11;
    if (error == 0)
        error = render_begin_surface(target, NULL, &output, &stencil, WIDTH, ROWS);
    if (error == 0) {
        replace_stencil(0x80);
        render_textured_rect(red_program, &texture, 0, 0, WIDTH, PART_ROWS, 0, 0, 1, 1);
        error = render_end_surface();
    }
    PRINT("stencil: scenes", error);
    if (error < 0)
        return;
    PRINT("stencil: pixels with the color", count_words(output_pixels, 0x40));
    PRINT("stencil: pixels with the first stencil", count_words(output_pixels, 0xC0));
    PRINT("stencil: pixels with the last stencil", count_words(output_pixels, 0x80));
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned char *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 5 * SURFACE_BYTES, &error);
    PRINT("allocate the memory", error);
    int created = render_create_target(WIDTH, ROWS, &target);
    if (created == 0)
        created = render_create_target(WIDTH, HALF_ROWS, &half_target);
    PRINT("create the render targets", created);
    // A U8 texture has one component, and the shader takes four
    static const SceGxmBlendInfo red_only
        = { SCE_GXM_COLOR_MASK_R,      SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FACTOR_ONE,
            SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO };
    color_program = render_color_program(NULL);
    texture_program = render_texture_program(NULL);
    red_program = render_texture_program_output(&red_only, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT("create the programs", color_program == NULL || texture_program == NULL || red_program == NULL ? -1 : 0);
    if (memory == NULL || created < 0 || color_program == NULL || texture_program == NULL || red_program == NULL)
        test_exit();

    color_case("color", 0, memory);
    color_case("color, whole texture", 1, memory + SURFACE_BYTES);
    stencil_case(memory + 2 * SURFACE_BYTES);
    test_exit();
    return 0;
}
