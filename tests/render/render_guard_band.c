// Checks how far past its viewport a draw reaches, and that a viewport with a negative width mirrors.
//
// Each case clears a linear A8B8G8R8 surface to 0 and draws one scene on it with a viewport smaller than the surface.
// The positions are in clip space with a w of 1, where the viewport is from -1 to 1. "all" is a rectangle from -4 to
// 4, "side" one from 1.125 to 1.375 in x and -1 to 1 in y, which is past the right side of the viewport.
// "halves" has red from -1 to 0 and green from 0 to 1 in x, to tell which side of the viewport is which.
// The test prints the first and last column and row that were drawn, and how many pixels between them were not.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <stdio.h>
#include <string.h>

#include "render.h"
#include "test.h"

#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u

typedef enum { ALL, SIDE, HALVES } draw;

static const char *draw_names[] = { "all", "side", "halves" };

static const struct {
    int width, height;
    float x, y, x_scale, y_scale;
    draw draw;
} cases[] = {
    { 128, 128, 64, 64, 16, -16, ALL },
    { 128, 128, 64, 64, 32, -16, ALL },
    { 128, 128, 64, 64, 16, 32, ALL },
    { 128, 128, 40, 80, 16, -16, ALL },
    { 128, 128, 64, 64, 16, -16, SIDE },
    { 128, 128, 64, 64, -16, -16, ALL },
    { 128, 128, 64, 64, -16, -16, SIDE },
    { 128, 128, 64, 64, 16, -16, HALVES },
    { 128, 128, 64, 64, -16, -16, HALVES },
    { 960, 544, 480, 272, 128, -128, ALL },
    { 960, 544, 480, 272, 240, -136, ALL },
    { 960, 544, 200, 272, 64, -64, SIDE },
};

static const float identity[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };

static void run_case(int index, SceGxmRenderTarget *target, SceGxmFragmentProgram *program, unsigned int *pixels) {
    const int width = cases[index].width, height = cases[index].height;
    char name[96];
    snprintf(name, sizeof(name), "%dx%d, viewport %d %d by %d %d, %s", width, height, (int)cases[index].x,
             (int)cases[index].y, (int)cases[index].x_scale, (int)cases[index].y_scale, draw_names[cases[index].draw]);
    memset(pixels, 0, width * height * 4);
    SceGxmColorSurface surface;
    int error = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width,
                                       height, width, pixels);
    if (error == 0)
        error = render_begin_surface(target, NULL, &surface, NULL, width, height);
    if (error == 0) {
        render_rect(program, 0, 0, width, height, 0.5f, 0);
        render_set_transform(identity);
        sceGxmSetViewport(render_context, cases[index].x, cases[index].x_scale, cases[index].y, cases[index].y_scale,
                          0.0f, 1.0f);
        if (cases[index].draw == ALL) {
            render_rect(program, -4, -4, 4, 4, 0.5f, RED);
        } else if (cases[index].draw == SIDE) {
            render_rect(program, 1.125f, -1, 1.375f, 1, 0.5f, RED);
        } else {
            render_rect(program, -1, -1, 0, 1, 0.5f, RED);
            render_rect(program, 0, -1, 1, 1, 0.5f, GREEN);
        }
        error = render_end_surface();
    }
    PRINTF(error, "%s: scene", name);
    if (error < 0)
        return;

    int left = width, right = -1, top = height, bottom = -1, drawn = 0;
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
            if (pixels[y * width + x] != 0) {
                left = x < left ? x : left;
                right = x > right ? x : right;
                top = y < top ? y : top;
                bottom = y > bottom ? y : bottom;
                drawn++;
            }
    PRINTF(left, "%s: first column", name);
    PRINTF(right, "%s: last column", name);
    PRINTF(top, "%s: first row", name);
    PRINTF(bottom, "%s: last row", name);
    PRINTF(drawn ? (right - left + 1) * (bottom - top + 1) - drawn : 0, "%s: pixels missing", name);
    if (cases[index].draw == HALVES && drawn) {
        PRINTF(pixels[top * width + left], "%s: color of the first column", name);
        PRINTF(pixels[top * width + right], "%s: color of the last column", name);
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    unsigned int *pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 960 * 544 * 4, &error);
    PRINT("allocate the surface memory", error);
    SceGxmRenderTarget *small, *large;
    int created = render_create_target(128, 128, &small);
    if (created == 0)
        created = render_create_target(960, 544, &large);
    PRINT("create the render targets", created);
    SceGxmFragmentProgram *program = render_color_program(NULL);
    PRINT("create the color program", program == NULL ? -1 : 0);
    if (pixels == NULL || created < 0 || program == NULL)
        test_exit();

    for (int i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); i++)
        run_case(i, cases[i].width == 128 ? small : large, program, pixels);
    test_exit();
    return 0;
}
