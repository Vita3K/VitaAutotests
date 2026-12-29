// Files that are written straight from the memory of surfaces after a scene drew to them, and files that are read
// straight into the memory of surfaces and textures that scenes used before.
//
// A surface has 256 by 256 pixels of 4 bytes, is linear and in USER_RW_UNCACHE memory. A scene draws 16 by 16 squares
// of 16 by 16 pixels to it, each in another color, or at another depth for the depth surface. The CPU doesn't access
// the memory before the file is written. The file is then read into other memory, where the CPU counts the pixels that
// are right, of 65536 (0x10000).
//
// A file for the other direction has other colors. The CPU counts the pixels that are right in the memory it was read
// into, or in a surface that a scene drew to with that memory as its texture.
#include <psp2/gxm.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 256
#define PIXELS (SIZE * SIZE)
#define BYTES (PIXELS * 4)
#define SQUARE 16
#define SQUARES (SIZE / SQUARE)
#define FILE_PATH "ux0:data/vita-autotests/render_surface_files.bin"

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *flat, *textured;
static unsigned int *copy;

static void check(const char *step, int result) {
    if (result >= 0)
        return;
    PRINT(step, result);
    sceIoRemove(FILE_PATH);
    test_exit();
}

static unsigned int *allocate(void) {
    int error = 0;
    unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BYTES, &error);
    check("allocate memory", error);
    return memory;
}

static unsigned int get_color(unsigned int square, unsigned int seed) {
    return 0xFF000000 | (square * 0x010305 + seed * 0x203040);
}

static float get_depth(unsigned int square) {
    return (square + 1) / 512.0f;
}

static unsigned int get_square(unsigned int pixel) {
    return pixel / SIZE / SQUARE * SQUARES + pixel % SIZE / SQUARE;
}

static unsigned int count_colors(const volatile unsigned int *pixels, unsigned int seed) {
    unsigned int right = 0;
    for (unsigned int i = 0; i < PIXELS; i++)
        right += pixels[i] == get_color(get_square(i), seed);
    return right;
}

static void begin(unsigned int *pixels, const SceGxmDepthStencilSurface *depth) {
    SceGxmColorSurface surface;
    check("init the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE,
                                 pixels));
    check("begin the scene", render_begin_surface(target, NULL, &surface, depth, SIZE, SIZE));
}

static void draw_squares(unsigned int *pixels, unsigned int seed) {
    begin(pixels, NULL);
    for (unsigned int i = 0; i < SQUARES * SQUARES; i++) {
        const float x = i % SQUARES * SQUARE, y = i / SQUARES * SQUARE;
        render_rect(flat, x, y, x + SQUARE, y + SQUARE, 0.5f, get_color(i, seed));
    }
    check("draw the squares", render_end_surface());
}

static void draw_depths(unsigned int *pixels, float *depths) {
    SceGxmDepthStencilSurface depth;
    check("init the depth surface",
          sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR,
                                        SIZE, depths, NULL));
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    begin(pixels, &depth);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    for (unsigned int i = 0; i < SQUARES * SQUARES; i++) {
        const float x = i % SQUARES * SQUARE, y = i / SQUARES * SQUARE;
        render_rect(flat, x, y, x + SQUARE, y + SQUARE, get_depth(i), 0xFFFFFFFF);
    }
    check("draw the depths", render_end_surface());
}

static void draw_texture(const SceGxmTexture *texture, unsigned int *pixels) {
    begin(pixels, NULL);
    render_textured_rect(textured, texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
    check("draw the texture", render_end_surface());
}

static SceUID open_file(int flags) {
    const SceUID fd = sceIoOpen(FILE_PATH, flags, 0666);
    check("open the file", fd);
    return fd;
}

// Writes the file from memory with sceIoWrite, or with sceIoPwrite behind the first bytes
static int write_file(const void *memory, int offset) {
    const SceUID fd = open_file(SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC);
    const int result = offset == 0 ? sceIoWrite(fd, memory, BYTES) : sceIoPwrite(fd, memory, BYTES, offset);
    check("close the file", sceIoClose(fd));
    return result;
}

static int read_file(void *memory, int offset) {
    const SceUID fd = open_file(SCE_O_RDONLY);
    const int result = offset == 0 ? sceIoRead(fd, memory, BYTES) : sceIoPread(fd, memory, BYTES, offset);
    check("close the file", sceIoClose(fd));
    return result;
}

// A file with the colors of a seed
static void make_file(unsigned int seed) {
    for (unsigned int i = 0; i < PIXELS; i++)
        copy[i] = get_color(get_square(i), seed);
    check("make a file", write_file(copy, 0));
}

static void clear_copy(void) {
    for (unsigned int i = 0; i < PIXELS; i++)
        copy[i] = 0;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    check("create the render target", render_create_target(SIZE, SIZE, &target));
    flat = render_color_program(NULL);
    textured = render_texture_program(NULL);
    check("create the programs", flat == NULL || textured == NULL ? -1 : 0);
    unsigned int *pixels = allocate(), *others = allocate(), *depths = allocate();
    int error = 0;
    copy = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, BYTES, &error);
    check("allocate the copy", error);

    draw_squares(pixels, 1);
    PRINT("write a surface", write_file(pixels, 0));
    clear_copy();
    PRINT("read the file", read_file(copy, 0));
    PRINT("right pixels in the file", count_colors(copy, 1));

    draw_squares(pixels, 2);
    PRINT("write a surface behind the start", write_file(pixels, 1000));
    clear_copy();
    PRINT("read the file", read_file(copy, 1000));
    PRINT("right pixels in the file", count_colors(copy, 2));

    draw_depths(pixels, (float *)depths);
    PRINT("write a depth surface", write_file(depths, 0));
    clear_copy();
    PRINT("read the file", read_file(copy, 0));
    unsigned int right = 0;
    for (unsigned int i = 0; i < PIXELS; i++)
        right += ((const float *)copy)[i] == get_depth(get_square(i));
    PRINT("right depths in the file", right);

    make_file(3);
    draw_squares(pixels, 4);
    PRINT("read a file into a surface", read_file(pixels, 0));
    PRINT("right pixels in its memory", count_colors(pixels, 3));

    make_file(5);
    draw_squares(pixels, 6);
    PRINT("read another file into it", read_file(pixels, 0));
    SceGxmTexture texture;
    check("init the texture",
          sceGxmTextureInitLinear(&texture, pixels, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, SIZE, SIZE, 0));
    draw_texture(&texture, others);
    PRINT("right pixels of a scene that samples it", count_colors(others, 5));

    make_file(7);
    PRINT("read a file into the texture", read_file(pixels, 0));
    draw_texture(&texture, others);
    PRINT("right pixels of the next scene", count_colors(others, 7));

    make_file(8);
    draw_squares(pixels, 9);
    PRINT("read a file into a surface again", read_file(pixels, 0));
    const unsigned int color = get_color(0, 10);
    begin(pixels, NULL);
    render_rect(flat, 0, 0, SQUARE, SQUARE, 0.5f, color);
    check("draw over it", render_end_surface());
    right = 0;
    for (unsigned int i = 0; i < PIXELS; i++)
        right += pixels[i] == (get_square(i) == 0 ? color : get_color(get_square(i), 8));
    PRINT("right pixels after a scene drew over one square", right);

    PRINT("remove the file", sceIoRemove(FILE_PATH));
    test_exit();
    return 0;
}
