// Checks which pixels a scene writes to a color surface with a clip, from sceGxmColorSurfaceSetClip().
// The render targets have 128 by 128 pixels. The surfaces are A8B8G8R8 and linear, except in the last cases, and have
// a pixel for each sample, or one for each pixel of the target if the scene downscales. A scene with 2x multisampling
// has to downscale. Each scene draws over all of its target, so also outside of the clip, except in "draw next to it".
// Pixels outside of the clip have to stay as they were, and the clip is in pixels of the surface.
//
// The first cases use new memory each time. The CPU fills it with white, a scene draws green with a clip, and the CPU
// counts the green and the white pixels and finds the first and last column and row with a green one:
// - "whole tiles", "any pixels" and "one pixel": clips of that kind
// - "no column": a clip whose last column is before its first one
// - "past the surface": a clip that ends outside of the surface
// - "with a region clip": the scene also has a region clip of the first 32 by 32 pixels
// - "draw next to it": the scene only draws to rows above the clip
//
// In the next cases only the GPU reads the surface, as a texture in a scene that copies it to other memory:
// - "two halves": a scene draws red with a clip of the left half, then one draws green with a clip of the right half
// - "after a scene": a scene draws red without a clip, then one draws green with a clip
// - "without the clip": then a scene draws blue without a clip
//
// The last cases draw green with a clip to white surfaces of other layouts and formats. The CPU copies their memory,
// and a scene reads the copy as a texture.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 128
#define MAX_PIXELS (2 * SIZE * 2 * SIZE)
#define WHITE 0xFFFFFFFFu
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

#define DOWNSCALE SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE
#define NONE SCE_GXM_COLOR_SURFACE_SCALE_NONE

struct clip {
    const char *name;
    unsigned int x_min, y_min, x_max, y_max;
};

static const struct mode {
    const char *name;
    SceGxmMultisampleMode multisample;
    SceGxmColorSurfaceScaleMode scale;
    // Columns and rows of the surface for each one of the target
    int scale_xy;
} modes[] = {
    { "1x", SCE_GXM_MULTISAMPLE_NONE, NONE, 1 },
    { "4x", SCE_GXM_MULTISAMPLE_4X, NONE, 2 },
    { "2x downscale", SCE_GXM_MULTISAMPLE_2X, DOWNSCALE, 1 },
    { "4x downscale", SCE_GXM_MULTISAMPLE_4X, DOWNSCALE, 1 },
};

static const struct clip clips[] = {
    { "whole tiles", 32, 64, 95, 127 },
    { "any pixels", 11, 22, 100, 71 },
    { "one pixel", 37, 41, 37, 41 },
    { "no column", 50, 22, 49, 71 },
    { "past the surface", 100, 91, 300, 4095 },
};

static const struct clip any_pixels = { "any pixels", 11, 22, 100, 71 };
static const struct clip left_half = { "left half", 0, 0, SIZE / 2 - 1, SIZE - 1 };
static const struct clip right_half = { "right half", SIZE / 2, 0, SIZE - 1, SIZE - 1 };

static SceGxmRenderTarget *targets[COUNT(modes)];
static SceGxmFragmentProgram *programs[COUNT(modes)];
static SceGxmFragmentProgram *texture_program;

// What the pixels of one color look like
struct area {
    int pixels, x0, y0, x1, y1;
};

static struct area find(const volatile unsigned int *pixels, int width, int height, unsigned int color) {
    struct area area = { 0, 0, 0, 0, 0 };
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            if (pixels[y * width + x] != color)
                continue;
            if (area.pixels == 0) {
                area.x0 = area.x1 = x;
                area.y0 = y;
            }
            area.x0 = x < area.x0 ? x : area.x0;
            area.x1 = x > area.x1 ? x : area.x1;
            area.y1 = y;
            area.pixels++;
        }
    }
    return area;
}

// Prints where the pixels drawn last are, and how many pixels have the color from before
static void print_pixels(const char *mode, const char *name, const volatile unsigned int *pixels, int width, int height,
                         unsigned int drawn, unsigned int before) {
    const struct area new = find(pixels, width, height, drawn);
    const struct area old = find(pixels, width, height, before);
    char line[160];
    const int length =
        sceClibSnprintf(line, sizeof(line), "%s, %s: %d drawn, columns %d to %d, rows %d to %d, %d as before\n", mode,
                        name, new.pixels, new.x0, new.x1, new.y0, new.y1, old.pixels);
    test_output(line, length);
}

static int make_surface(SceGxmColorSurface *surface, const struct mode *mode, SceGxmColorFormat format,
                        SceGxmColorSurfaceType type, const struct clip *clip, volatile void *memory) {
    const int size = SIZE * mode->scale_xy;
    const int error = sceGxmColorSurfaceInit(surface, format, type, mode->scale, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                             size, size, size, (void *)memory);
    if (error == 0 && clip != NULL)
        sceGxmColorSurfaceSetClip(surface, clip->x_min, clip->y_min, clip->x_max, clip->y_max);
    return error;
}

// Draws the rectangle from (0, 0) to (width, height) of the target in one color
static int draw(int mode, const SceGxmColorSurface *surface, const SceGxmValidRegion *region_clip, int width,
                int height, unsigned int color) {
    int error = render_begin_surface(targets[mode], NULL, surface, NULL, SIZE, SIZE);
    if (error < 0) {
        // This clears the error for the next scene
        render_end_surface();
        return error;
    }
    if (region_clip != NULL)
        sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, region_clip->xMax, region_clip->yMax);
    render_rect(programs[mode], 0, 0, width, height, 0.5f, color);
    return render_end_surface();
}

static void fill(volatile unsigned int *memory, int count, unsigned int value) {
    for (int i = 0; i < count; i++)
        memory[i] = value;
}

static void run_clip(int mode, const char *name, const struct clip *clip, const SceGxmValidRegion *region_clip,
                     int width, int height, volatile unsigned int *memory) {
    const int size = SIZE * modes[mode].scale_xy;
    fill(memory, size * size, WHITE);
    SceGxmColorSurface surface;
    int error = make_surface(&surface, &modes[mode], SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, clip,
                             memory);
    if (error == 0)
        error = draw(mode, &surface, region_clip, width, height, GREEN);
    if (error < 0) {
        PRINTF(error, "%s, %s: error", modes[mode].name, name);
        return;
    }
    print_pixels(modes[mode].name, name, memory, size, size, GREEN, WHITE);
}

// Draws the texture to the memory of output
static int copy_texture(const SceGxmTexture *texture, volatile unsigned int *output) {
    fill(output, SIZE * SIZE, 0);
    SceGxmColorSurface surface;
    int error = make_surface(&surface, &modes[0], SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, NULL,
                             output);
    if (error == 0)
        error = render_begin_surface(targets[0], NULL, &surface, NULL, SIZE, SIZE);
    if (error < 0) {
        render_end_surface();
        return error;
    }
    render_textured_rect(texture_program, texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
    return render_end_surface();
}

// Scenes on one surface that the CPU doesn't read
static void run_gpu_reads(volatile unsigned int *memory, volatile unsigned int *output) {
    SceGxmColorSurface all, clipped, left, right;
    SceGxmTexture texture;
    const SceGxmColorFormat format = SCE_GXM_COLOR_FORMAT_A8B8G8R8;
    const SceGxmColorSurfaceType type = SCE_GXM_COLOR_SURFACE_LINEAR;
    int error = make_surface(&all, &modes[0], format, type, NULL, memory);
    if (error == 0)
        error = make_surface(&clipped, &modes[0], format, type, &any_pixels, memory);
    if (error == 0)
        error = make_surface(&left, &modes[0], format, type, &left_half, memory);
    if (error == 0)
        error = make_surface(&right, &modes[0], format, type, &right_half, memory);
    if (error == 0)
        error = sceGxmTextureInitLinear(&texture, (void *)memory, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, SIZE, SIZE, 1);
    PRINT("surfaces for the GPU", error);
    if (error < 0)
        return;

    fill(memory, SIZE * SIZE, WHITE);
    error = draw(0, &left, NULL, SIZE, SIZE, RED);
    if (error == 0)
        error = draw(0, &right, NULL, SIZE, SIZE, GREEN);
    if (error == 0)
        error = copy_texture(&texture, output);
    PRINT("two halves", error);
    print_pixels("read as a texture", "two halves", output, SIZE, SIZE, GREEN, RED);

    error = draw(0, &all, NULL, SIZE, SIZE, RED);
    if (error == 0)
        error = draw(0, &clipped, NULL, SIZE, SIZE, GREEN);
    if (error == 0)
        error = copy_texture(&texture, output);
    PRINT("after a scene", error);
    print_pixels("read as a texture", "after a scene", output, SIZE, SIZE, GREEN, RED);

    error = draw(0, &all, NULL, SIZE, SIZE, BLUE);
    if (error == 0)
        error = copy_texture(&texture, output);
    PRINT("without the clip", error);
    print_pixels("read as a texture", "without the clip", output, SIZE, SIZE, BLUE, RED);
}

static const struct layout {
    const char *name;
    SceGxmColorSurfaceType type;
    SceGxmColorFormat format;
    SceGxmTextureFormat texture_format;
    int (*init_texture)(SceGxmTexture *texture, const void *data, SceGxmTextureFormat format, unsigned int width,
                        unsigned int height, unsigned int mip_count);
    int bytes_per_pixel;
} layouts[] = {
    { "tiled", SCE_GXM_COLOR_SURFACE_TILED, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8,
      sceGxmTextureInitTiled, 4 },
    { "swizzled", SCE_GXM_COLOR_SURFACE_SWIZZLED, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8,
      sceGxmTextureInitSwizzled, 4 },
    { "linear R5G6B5", SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_FORMAT_R5G6B5, SCE_GXM_TEXTURE_FORMAT_R5G6B5,
      sceGxmTextureInitLinear, 2 },
};

static void run_layout(const struct layout *layout, volatile unsigned int *memory, unsigned int *copy,
                       volatile unsigned int *output) {
    const int words = SIZE * SIZE * layout->bytes_per_pixel / 4;
    fill(memory, words, WHITE);
    SceGxmColorSurface surface;
    SceGxmTexture texture;
    int error = make_surface(&surface, &modes[0], layout->format, layout->type, &any_pixels, memory);
    if (error == 0)
        error = draw(0, &surface, NULL, SIZE, SIZE, GREEN);
    if (error == 0) {
        for (int i = 0; i < words; i++)
            copy[i] = memory[i];
        error = layout->init_texture(&texture, copy, layout->texture_format, SIZE, SIZE, 1);
    }
    if (error == 0)
        error = copy_texture(&texture, output);
    if (error < 0) {
        PRINTF(error, "%s: error", layout->name);
        return;
    }
    print_pixels(layout->name, any_pixels.name, output, SIZE, SIZE, GREEN, WHITE);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    for (unsigned int i = 0; i < COUNT(modes) && error == 0; i++) {
        error = render_create_target_multisample(SIZE, SIZE, modes[i].multisample, &targets[i]);
        if (error == 0)
            programs[i] = render_color_program_multisample(NULL, modes[i].multisample, &error);
    }
    PRINT("create the render targets and programs", error);
    if (error < 0)
        test_exit();
    // One part for each of the first cases, two for the scenes that the GPU reads and one for each layout
    const int first_cases = COUNT(modes) * COUNT(clips) + 2;
    volatile unsigned int *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                          (first_cases + 2 + COUNT(layouts)) * MAX_PIXELS * 4, &error);
    unsigned int *copies = render_texture_memory(COUNT(layouts) * SIZE * SIZE * 4);
    texture_program = render_texture_program(NULL);
    PRINT("allocate the memory", error);
    PRINT("textures and their program", copies != NULL && texture_program != NULL);
    if (memory == NULL || copies == NULL || texture_program == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(modes); i++) {
        for (unsigned int j = 0; j < COUNT(clips); j++) {
            run_clip(i, clips[j].name, &clips[j], NULL, SIZE, SIZE, memory);
            memory += MAX_PIXELS;
        }
    }
    static const SceGxmValidRegion one_tile = { 31, 31 };
    run_clip(0, "with a region clip", &any_pixels, &one_tile, SIZE, SIZE, memory);
    memory += MAX_PIXELS;
    run_clip(0, "draw next to it", &any_pixels, NULL, SIZE, 20, memory);
    memory += MAX_PIXELS;

    volatile unsigned int *output = memory;
    memory += MAX_PIXELS;
    run_gpu_reads(memory, output);
    for (unsigned int i = 0; i < COUNT(layouts); i++) {
        memory += MAX_PIXELS;
        run_layout(&layouts[i], memory, copies + i * SIZE * SIZE, output);
    }
    test_exit();
    return 0;
}
