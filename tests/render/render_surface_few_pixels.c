// Checks scenes on surfaces of a few pixels, down to a single one. Games draw to them to find the average brightness of
// a picture.
//
// Every surface is linear, in USER_RW_UNCACHE memory that is new for each case, and the CPU fills all of it with grey
// before the first scene. Nothing reads a surface before the last scene of a case is done.
// - "WIDTHxHEIGHT": a scene on an A8B8G8R8 surface of that size with a stride of 8 pixels draws each pixel in a color
//   of its own. A second scene draws the surface as a texture with point filtering to an output of 64 by 64 pixels that
//   it cleared to black, so that each pixel of the surface covers 8 by 8 pixels. The test prints how many pixels of the
//   surface and of the output are as they should be, and how many pixels around the surface are still grey.
// - "averages": an image of 16 by 16 texels is drawn to a surface of 8 by 8 pixels, that one to a surface of 4 by 4,
//   and so on until a single pixel is left. The filter is linear and samples in the middle of four texels, so each
//   pixel is the average of them. All averages can be held exactly by the format. The last surface is then drawn over
//   an output of 8 by 8 pixels, with the point and with the linear filter. The test prints the pixels in the corners of
//   every surface, and the first pixel of the outputs with the number of pixels that are the same.
// - "averages in one target": the same, but all scenes use the render target of 16 by 16 pixels, with a valid region of
//   the size of the surface, and the surfaces have a stride of 16 pixels
// Each scene is waited for.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define STRIDE 8
#define ROWS 8
#define BLOCK 8
#define OUTPUT_SIDE 64
#define IMAGE_SIDE 16
#define STEPS 4
#define GREY 0xFF808080u
#define BLACK 0xFF000000u
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

typedef struct size {
    int width, height;
} size;

static const size sizes[] = {
    { 1, 1 }, { 2, 1 }, { 1, 2 }, { 3, 1 }, { 1, 3 }, { 3, 3 }, { 5, 2 }, { 2, 5 }, { 7, 7 },
};

typedef struct average_case {
    const char *name;
    SceGxmColorFormat surface_format;
    SceGxmTextureFormat texture_format;
    SceGxmOutputRegisterSize register_size;
    // 32 bit words of a pixel
    int words;
    int one_target;
} average_case;

static const average_case average_cases[] = {
    { "averages", SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, 1,
      0 },
    { "averages in one target", SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8,
      SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, 1, 1 },
    { "averages of half floats", SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR, SCE_GXM_TEXTURE_FORMAT_F16F16F16F16_ABGR,
      SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, 2, 0 },
    { "averages of half floats in one target", SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR,
      SCE_GXM_TEXTURE_FORMAT_F16F16F16F16_ABGR, SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, 2, 1 },
};

static SceGxmFragmentProgram *color_program, *texture_program, *half_program;

static volatile unsigned int *make_memory(int words, int *error) {
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, words * 4, error);
    if (memory != NULL)
        for (int i = 0; i < words; i++)
            memory[i] = GREY;
    return memory;
}

// A linear texture starts with the address modes CLAMP. One with a stride has only one filter.
static int set_filter(SceGxmTexture *texture, int has_stride, SceGxmTextureFilter filter) {
    const int error = has_stride ? 0 : sceGxmTextureSetMinFilter(texture, filter);
    return error < 0 ? error : sceGxmTextureSetMagFilter(texture, filter);
}

static unsigned int get_color(int index) {
    return 0xFF000000 | (index * 5 + 7) << 16 | (250 - index * 4) << 8 | (index * 3 + 40);
}

static int draw_pixels(const size *image, volatile unsigned int *memory) {
    SceGxmRenderTarget *target;
    SceGxmColorSurface surface;
    int error = render_create_target(image->width, image->height, &target);
    if (error < 0)
        return error;
    error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                   SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, image->width,
                                   image->height, STRIDE, (void *)memory);
    if (error == 0)
        error = render_begin_surface(target, NULL, &surface, NULL, image->width, image->height);
    if (error == 0) {
        for (int y = 0; y < image->height; y++)
            for (int x = 0; x < image->width; x++)
                render_rect(color_program, x, y, x + 1, y + 1, 0.5f, get_color(y * image->width + x));
        error = render_end_surface();
    }
    sceGxmDestroyRenderTarget(target);
    return error;
}

static int draw_blocks(const size *image, volatile unsigned int *memory, SceGxmRenderTarget *target,
                       volatile unsigned int *output) {
    SceGxmTexture texture;
    SceGxmColorSurface surface;
    // A linear texture has a stride of 8 texels for every width up to 8
    int error = sceGxmTextureInitLinear(&texture, (const void *)memory, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, image->width,
                                        image->height, 0);
    if (error == 0)
        error = set_filter(&texture, 0, SCE_GXM_TEXTURE_FILTER_POINT);
    if (error == 0)
        error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                       OUTPUT_SIDE, OUTPUT_SIDE, OUTPUT_SIDE, (void *)output);
    if (error == 0)
        error = render_begin_surface(target, NULL, &surface, NULL, OUTPUT_SIDE, OUTPUT_SIDE);
    if (error < 0)
        return error;
    render_rect(color_program, 0, 0, OUTPUT_SIDE, OUTPUT_SIDE, 0.5f, BLACK);
    render_textured_rect(texture_program, &texture, 0, 0, image->width * BLOCK, image->height * BLOCK, 0, 0, 1, 1);
    return render_end_surface();
}

static void test_size(const size *image, SceGxmRenderTarget *output_target) {
    char line[96];
    int error = 0;
    volatile unsigned int *memory = make_memory(STRIDE * ROWS, &error);
    volatile unsigned int *output = memory != NULL ? make_memory(OUTPUT_SIDE * OUTPUT_SIDE, &error) : NULL;
    if (error == 0)
        error = draw_pixels(image, memory);
    if (error == 0)
        error = draw_blocks(image, memory, output_target, output);
    if (error < 0) {
        PRINTF(error, "%dx%d", image->width, image->height);
        return;
    }
    int drawn = 0, grey = 0, blocks = 0;
    for (int y = 0; y < ROWS; y++) {
        for (int x = 0; x < STRIDE; x++) {
            if (x < image->width && y < image->height)
                drawn += memory[y * STRIDE + x] == get_color(y * image->width + x);
            else
                grey += memory[y * STRIDE + x] == GREY;
        }
    }
    for (int y = 0; y < OUTPUT_SIDE; y++) {
        for (int x = 0; x < OUTPUT_SIDE; x++) {
            const int column = x / BLOCK, row = y / BLOCK;
            const int covered = column < image->width && row < image->height;
            blocks += output[y * OUTPUT_SIDE + x] == (covered ? get_color(row * image->width + column) : BLACK);
        }
    }
    const int length = sceClibSnprintf(line, sizeof(line),
                                       "%dx%d: %d pixels drawn, %d around it grey, %d of %d sampled\n", image->width,
                                       image->height, drawn, grey, blocks, OUTPUT_SIDE * OUTPUT_SIDE);
    test_output(line, length);
}

// An image whose averages of 2, 4, 8 and 16 texels a side are exact
static void fill_image(const average_case *test, unsigned int *image) {
    // 0 to 4 as half floats
    static const unsigned int halves[] = { 0x0000, 0x3C00, 0x4000, 0x4200, 0x4400 };
    for (int y = 0; y < IMAGE_SIDE; y++) {
        for (int x = 0; x < IMAGE_SIDE; x++) {
            const unsigned int red = x / 8 * 2 + x % 2, green = y / 4, blue = (x + y) % 2;
            if (test->words == 1) {
                *image++ = 0xFF000000 | blue * 128 << 16 | (96 + green * 32) << 8 | red * 64;
            } else {
                *image++ = halves[green + 1] << 16 | halves[red];
                *image++ = halves[1] << 16 | halves[blue];
            }
        }
    }
}

// Draws texture over a surface of side pixels a side
static int draw_step(const average_case *test, const SceGxmTexture *texture, volatile unsigned int *memory, int side,
                     SceGxmRenderTarget *shared_target) {
    const SceGxmValidRegion region = { side - 1, side - 1 };
    SceGxmRenderTarget *target = shared_target;
    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, test->surface_format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, test->register_size, side, side,
                                       shared_target != NULL ? IMAGE_SIDE : STRIDE, (void *)memory);
    if (error == 0 && shared_target == NULL)
        error = render_create_target(side, side, &target);
    if (error < 0)
        return error;
    error = render_begin_surface(target, shared_target != NULL ? &region : NULL, &surface, NULL, side, side);
    if (error == 0) {
        render_textured_rect(test->words == 1 ? texture_program : half_program, texture, 0, 0, side, side, 0, 0, 1, 1);
        error = render_end_surface();
    }
    if (shared_target == NULL)
        sceGxmDestroyRenderTarget(target);
    return error;
}

static int init_surface_texture(const average_case *test, SceGxmTexture *texture, volatile unsigned int *memory,
                                int side, SceGxmTextureFilter filter) {
    int error;
    if (test->one_target)
        error = sceGxmTextureInitLinearStrided(texture, (const void *)memory, test->texture_format, side, side,
                                               IMAGE_SIDE * test->words * 4);
    else
        error = sceGxmTextureInitLinear(texture, (const void *)memory, test->texture_format, side, side, 0);
    return error < 0 ? error : set_filter(texture, test->one_target, filter);
}

static int run_averages(const average_case *test, SceGxmRenderTarget *shared_target, unsigned int *image,
                        volatile unsigned int **steps, volatile unsigned int **outputs) {
    static const SceGxmTextureFilter filters[] = { SCE_GXM_TEXTURE_FILTER_POINT, SCE_GXM_TEXTURE_FILTER_LINEAR };
    SceGxmTexture texture;
    int error = sceGxmTextureInitLinear(&texture, image, test->texture_format, IMAGE_SIDE, IMAGE_SIDE, 0);
    if (error == 0)
        error = set_filter(&texture, 0, SCE_GXM_TEXTURE_FILTER_LINEAR);
    for (int i = 0; i < STEPS && error == 0; i++) {
        const int side = IMAGE_SIDE >> (i + 1);
        error = draw_step(test, &texture, steps[i], side, shared_target);
        if (error == 0)
            error = init_surface_texture(test, &texture, steps[i], side, SCE_GXM_TEXTURE_FILTER_LINEAR);
    }
    for (int i = 0; i < 2 && error == 0; i++) {
        error = init_surface_texture(test, &texture, steps[STEPS - 1], 1, filters[i]);
        if (error == 0)
            error = draw_step(test, &texture, outputs[i], IMAGE_SIDE / 2, shared_target);
    }
    return error;
}

static void print_pixel(const char *name, const average_case *test, const volatile unsigned int *pixel) {
    char line[128];
    int length;
    if (test->words == 1)
        length = sceClibSnprintf(line, sizeof(line), "%s, %s: 0x%08X\n", test->name, name, pixel[0]);
    else
        length = sceClibSnprintf(line, sizeof(line), "%s, %s: 0x%08X 0x%08X\n", test->name, name, pixel[0], pixel[1]);
    test_output(line, length);
}

static void test_averages(const average_case *test, SceGxmRenderTarget *shared_target) {
    static const char *const output_names[] = { "point filter", "linear filter" };
    const int stride = (test->one_target ? IMAGE_SIDE : STRIDE) * test->words;
    volatile unsigned int *steps[STEPS] = { NULL }, *outputs[2] = { NULL };
    char name[64];
    int error = 0;
    unsigned int *image = render_texture_memory(IMAGE_SIDE * IMAGE_SIDE * test->words * 4);
    if (image == NULL) {
        PRINT(test->name, -1);
        return;
    }
    fill_image(test, image);
    for (int i = 0; i < STEPS && error == 0; i++)
        steps[i] = make_memory(stride * ROWS, &error);
    for (int i = 0; i < 2 && error == 0; i++)
        outputs[i] = make_memory(stride * ROWS, &error);
    if (error == 0)
        error = run_averages(test, test->one_target ? shared_target : NULL, image, steps, outputs);
    if (error < 0) {
        PRINT(test->name, error);
        return;
    }
    // The CPU reads the last surface first
    for (int i = STEPS - 1; i >= 0; i--) {
        const int last = (IMAGE_SIDE >> (i + 1)) - 1;
        for (int corner = 0; corner < (last ? 4 : 1); corner++) {
            const int x = corner & 1 ? last : 0, y = corner & 2 ? last : 0;
            sceClibSnprintf(name, sizeof(name), "%dx%d (%d, %d)", last + 1, last + 1, x, y);
            print_pixel(name, test, steps[i] + y * stride + x * test->words);
        }
    }
    for (int i = 0; i < 2; i++) {
        int same = 0;
        for (int y = 0; y < IMAGE_SIDE / 2; y++) {
            for (int x = 0; x < IMAGE_SIDE / 2; x++) {
                int words = 0;
                for (int word = 0; word < test->words; word++)
                    words += outputs[i][y * stride + x * test->words + word] == outputs[i][word];
                same += words == test->words;
            }
        }
        sceClibSnprintf(name, sizeof(name), "%s, %d pixels", output_names[i], same);
        print_pixel(name, test, outputs[i]);
    }
}

int main(void) {
    SceGxmRenderTarget *output_target, *shared_target;
    const int init = render_init();
    if (init < 0)
        test_exit();

    int error = render_create_target(OUTPUT_SIDE, OUTPUT_SIDE, &output_target);
    if (error == 0)
        error = render_create_target(IMAGE_SIDE, IMAGE_SIDE, &shared_target);
    if (error < 0) {
        PRINT("render targets", error);
        test_exit();
    }
    color_program = render_color_program(NULL);
    texture_program = render_texture_program(NULL);
    half_program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    if (color_program == NULL || texture_program == NULL || half_program == NULL) {
        PRINT("programs", error);
        test_exit();
    }

    for (unsigned int i = 0; i < COUNT(sizes); i++)
        test_size(&sizes[i], output_target);
    for (unsigned int i = 0; i < COUNT(average_cases); i++)
        test_averages(&average_cases[i], shared_target);
    test_exit();
    return 0;
}
