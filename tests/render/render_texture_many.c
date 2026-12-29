// Scenes that read more textures, palettes and kinds of sampling than an emulator may keep at once. Each draw covers
// one pixel with one texel, and the CPU counts the pixels that have another color than the texel.
//
// - 1500 textures of 4 by 4 texels, each in its own memory, in one scene. Then the same scene again, the scene in the
//   other order after the CPU changed all of them, and a scene that goes through them twice.
// - 600 palettes of 256 colors for textures with the same texels.
// - One texture with a color for each of its levels, sampled with 900 pairs of LOD bias and wraps. A bias of 31 is
//   none, and 8 are one level. The nearest level is read, and those halfway between two levels are left out.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 64
#define HEIGHT 48
#define TEXTURES 1500
#define PALETTES 600
#define SIDE 64
#define LEVELS 7
// Where the texel that the draws read, the second of the third row, is in the memory of a texture
#define TEXEL 6

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static SceGxmColorSurface surface;
static volatile unsigned int *pixels;
static SceGxmTexture textures[TEXTURES];
static unsigned int expected[WIDTH * HEIGHT];
static int drawn;

static unsigned int get_color(unsigned int i, unsigned int seed) {
    return 0xFF000000 | (i * 0x030507 + seed * 0x142536);
}

static void check(const char *step, int result) {
    if (result >= 0)
        return;
    PRINT(step, result);
    test_exit();
}

static void begin(void) {
    drawn = 0;
    // No texel has this color
    for (int i = 0; i < WIDTH * HEIGHT; i++)
        pixels[i] = 0;
    check("begin the scene", render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT));
}

static void draw(const SceGxmTexture *texture, unsigned int color) {
    const float x = drawn % WIDTH, y = drawn / WIDTH;
    const float width = sceGxmTextureGetWidth(texture), height = sceGxmTextureGetHeight(texture);
    render_textured_rect(program, texture, x, y, x + 1, y + 1, 1 / width, 2 / height, 2 / width, 3 / height);
    expected[drawn++] = color;
}

static void end(const char *name) {
    const int error = render_end_surface();
    int right = 0;
    for (int i = 0; i < drawn; i++)
        right += pixels[i] == expected[i];
    PRINTF(error, "%s: scene", name);
    PRINTF(drawn - right, "%s: wrong pixels of %d", name, drawn);
}

static void set_points(SceGxmTexture *texture) {
    check("set the min filter", sceGxmTextureSetMinFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT));
    check("set the mag filter", sceGxmTextureSetMagFilter(texture, SCE_GXM_TEXTURE_FILTER_POINT));
}

static void set_texels(unsigned int *data, unsigned int seed) {
    for (int i = 0; i < TEXTURES * 16; i++)
        data[i] = i % 16 == TEXEL ? get_color(i / 16, seed) : get_color(i, seed + 1);
}

static void draw_textures(void) {
    unsigned int *data = render_texture_memory(TEXTURES * 16 * sizeof(*data));
    set_texels(data, 1);
    for (int i = 0; i < TEXTURES; i++) {
        check("init a texture", sceGxmTextureInitSwizzled(&textures[i], data + i * 16,
                                                          SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 4, 4, 0));
        set_points(&textures[i]);
    }
    for (int scene = 0; scene < 2; scene++) {
        begin();
        for (int i = 0; i < TEXTURES; i++)
            draw(&textures[i], get_color(i, 1));
        end(scene == 0 ? "textures" : "textures again");
    }
    set_texels(data, 3);
    begin();
    for (int i = TEXTURES - 1; i >= 0; i--)
        draw(&textures[i], get_color(i, 3));
    end("textures that changed, in the other order");
    begin();
    for (int i = 0; i < 2 * TEXTURES; i++)
        draw(&textures[i % TEXTURES], get_color(i % TEXTURES, 3));
    end("textures twice in a scene");
}

static void draw_palettes(void) {
    unsigned char *data = render_texture_memory(16);
    unsigned int *palettes = render_texture_memory(PALETTES * 256 * sizeof(*palettes));
    for (int i = 0; i < 16; i++)
        data[i] = 100 + i;
    for (int i = 0; i < PALETTES * 256; i++)
        palettes[i] = get_color(i, 5);
    for (int i = 0; i < PALETTES; i++) {
        check("init a texture with a palette",
              sceGxmTextureInitSwizzled(&textures[i], data, SCE_GXM_TEXTURE_FORMAT_P8_ABGR, 4, 4, 0));
        set_points(&textures[i]);
        check("set a palette", sceGxmTextureSetPalette(&textures[i], palettes + i * 256));
    }
    for (int scene = 0; scene < 2; scene++) {
        begin();
        for (int i = 0; i < PALETTES; i++)
            draw(&textures[i], get_color(i * 256 + 100 + TEXEL, 5));
        end(scene == 0 ? "palettes" : "palettes again");
    }
}

static void draw_samplers(void) {
    static const SceGxmTextureAddrMode modes[] = { SCE_GXM_TEXTURE_ADDR_REPEAT, SCE_GXM_TEXTURE_ADDR_MIRROR,
                                                   SCE_GXM_TEXTURE_ADDR_CLAMP, SCE_GXM_TEXTURE_ADDR_MIRROR_CLAMP };
    unsigned int *data = render_texture_memory(2 * SIDE * SIDE * sizeof(*data));
    unsigned int *texel = data;
    for (int level = 0; level < LEVELS; level++)
        for (int i = 0; i < (SIDE >> level) * (SIDE >> level); i++)
            *texel++ = get_color(level, 6);
    int count = 0;
    for (int bias = 0; bias < 64; bias++) {
        if (bias > 31 && (bias - 31) % 8 == 4)
            continue;
        for (int i = 0; i < 15; i++) {
            SceGxmTexture *const texture = &textures[count++];
            check("init a texture with levels",
                  sceGxmTextureInitSwizzled(texture, data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SIDE, SIDE, LEVELS));
            set_points(texture);
            check("set the mip filter", sceGxmTextureSetMipFilter(texture, SCE_GXM_TEXTURE_MIP_FILTER_DISABLED));
            check("set the LOD bias", sceGxmTextureSetLodBias(texture, bias));
            check("set the wrap across", sceGxmTextureSetUAddrMode(texture, modes[i % 4]));
            check("set the wrap down", sceGxmTextureSetVAddrMode(texture, modes[i / 4]));
        }
    }
    for (int scene = 0; scene < 2; scene++) {
        begin();
        for (int i = 0; i < count; i++) {
            const int bias = sceGxmTextureGetLodBias(&textures[i]);
            draw(&textures[i], get_color(bias > 31 ? (bias - 31 + 4) / 8 : 0, 6));
        }
        end(scene == 0 ? "samplers" : "samplers again");
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    void *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, WIDTH * HEIGHT * 4, &error);
    check("allocate the surface", error);
    pixels = memory;
    check("create the render target", render_create_target(WIDTH, HEIGHT, &target));
    program = render_texture_program(NULL);
    check("create the program", program == NULL ? -1 : 0);
    check("initialize the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH, HEIGHT,
                                 WIDTH, memory));
    draw_textures();
    draw_palettes();
    draw_samplers();
    test_exit();
    return 0;
}
