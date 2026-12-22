// Checks that a texture shows what was written to the last tiles of a surface after its last scene. The
// surface is 512x40 pixels, A8B8G8R8 tiled with a stride of 512, so its last row of tiles is only partly
// used. The texture has the same memory, size, format and layout, with point filtering. All memory is
// USER_RW_UNCACHE mapped for GPU reads and writes. Tile 15 of the second row of tiles, at pixel (480, 32),
// is the last one in memory.
// A scene clears the surface to one color, sceGxmFinish returns and the CPU reads the surface. Then all
// 32x32 pixels of that tile get another color, and a scene draws the texture over a 512x40 linear surface.
// After sceGxmFinish the test counts the pixels of the tile the drawn surface shows in the new color, of
// 32x8, and the other ones that show the first color.
// The cases differ in what writes the tile: the CPU, or sceGxmTransferFill with a wait for
// sceGxmTransferFinish. Each has 4 rounds with colors of their own and prints the sums.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 512u
#define HEIGHT 40u
#define TILE 32u
#define TILE_ROWS 2u
#define SURFACE_WORDS (WIDTH * TILE * TILE_ROWS)
#define LAST_TILE (SURFACE_WORDS - TILE * TILE)
#define ROUNDS 4
#define CLEAR_COLOR(round) (0xFF000000u | ((round) + 1) * 0x10u)
#define TILE_COLOR(round) (0xFF000000u | ((round) + 1) * 0x1000u)
#define FORMAT SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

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

static int begin_scene(volatile unsigned int *memory, SceGxmColorSurfaceType type) {
    SceGxmColorSurface surface;
    const int result = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, type,
                                              SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                              WIDTH, HEIGHT, WIDTH, (void *)memory);
    if (result < 0)
        return result;
    return render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
}

static int fill_tile(volatile unsigned int *tile, unsigned int color) {
    const int result = sceGxmTransferFill(color, FORMAT, (void *)tile, 0, 0, TILE, TILE, TILE * 4, NULL, 0, NULL);
    return result < 0 ? result : sceGxmTransferFinish();
}

static void run_case(const char *name, int transfer) {
    volatile unsigned int *surface = surface_memory(SURFACE_WORDS * 4);
    volatile unsigned int *drawn = surface_memory(WIDTH * HEIGHT * 4);
    SceGxmTexture texture;
    int error = sceGxmTextureInitTiled(&texture, (const void *)surface, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, WIDTH,
                                       HEIGHT, 0);
    unsigned int cleared = 0, tile_pixels = 0, other_pixels = 0;
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        error = begin_scene(surface, SCE_GXM_COLOR_SURFACE_TILED);
        if (error == 0) {
            render_clear(CLEAR_COLOR(round));
            error = render_end_surface();
        }
        for (unsigned int i = 0; i < WIDTH * TILE; i++)
            cleared += surface[i] == CLEAR_COLOR(round);

        volatile unsigned int *tile = surface + LAST_TILE;
        if (transfer && error == 0)
            error = fill_tile(tile, TILE_COLOR(round));
        for (unsigned int i = 0; !transfer && i < TILE * TILE; i++)
            tile[i] = TILE_COLOR(round);

        if (error == 0)
            error = begin_scene(drawn, SCE_GXM_COLOR_SURFACE_LINEAR);
        if (error == 0) {
            render_textured_rect(program, &texture, 0, 0, WIDTH, HEIGHT, 0, 0, 1, 1);
            error = render_end_surface();
        }
        for (unsigned int y = 0; y < HEIGHT; y++) {
            for (unsigned int x = 0; x < WIDTH; x++) {
                const unsigned int pixel = drawn[y * WIDTH + x];
                if (x >= WIDTH - TILE && y >= TILE)
                    tile_pixels += pixel == TILE_COLOR(round);
                else
                    other_pixels += pixel == CLEAR_COLOR(round);
            }
        }
    }
    PRINTF(error, "%s: scenes", name);
    PRINTF(cleared, "%s: pixels of the first row of tiles in memory", name);
    PRINTF(tile_pixels, "%s: drawn pixels of the last tile", name);
    PRINTF(other_pixels, "%s: drawn pixels of the other tiles", name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    program = render_texture_program(NULL);
    if (created < 0 || program == NULL)
        test_exit();

    run_case("CPU", 0);
    run_case("fill", 1);
    test_exit();
    return 0;
}
