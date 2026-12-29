// What a scene keeps of the mask bits, which mask updates set. The formats DF32M and DF32M_S8 have the mask bit of a
// sample in bit 31 of its depth. A surface with force store writes the bits, and a scene with force load starts with
// them.
// For each format the first scene only has two mask updates, 0 everywhere and then 1 in the middle, and stores its
// depth stencil surface. The second one loads it and draws a green rectangle over everything. The CPU then clears the
// bit for the left half of the samples in memory and sets it for the right half, and a third scene draws the same.
// The color surface is linear A8B8G8R8 with 64 by 64 pixels and starts with 0 in each scene. A scene is printed as 8
// rows of 8 letters, one for each cell of 8 by 8 pixels: G when all of it is green, a dot when all of it is still 0, a
// question mark for anything else. The bits in memory are printed the same way, with 1, 0 and a question mark.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define CELL 8
#define CELLS (SIZE / CELL)
#define TILE 32
#define PIXELS (SIZE * SIZE)
#define GREEN 0xFF00FF00u
#define MASK_BIT 0x80000000u

static const struct format_case {
    const char *name;
    SceGxmDepthStencilFormat format;
} formats[] = {
    { "DF32M", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M },
    { "DF32M_S8", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M_S8 },
};

static volatile unsigned int *pixels;
static volatile unsigned int *depth_memory;
static void *stencil_memory;
static SceGxmColorSurface surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static SceGxmFragmentProgram *mask_program;

// The surfaces have tiles of 32 by 32 samples
static volatile unsigned int *depth_of(int x, int y) {
    const int tile = (y / TILE) * (SIZE / TILE) + x / TILE;
    return &depth_memory[tile * TILE * TILE + (y % TILE) * TILE + x % TILE];
}

static char letter_of(int x, int y) {
    const unsigned int color = pixels[y * SIZE + x];
    return color == 0 ? '.' : color == GREEN ? 'G' : '?';
}

static char mask_of(int x, int y) {
    return *depth_of(x, y) & MASK_BIT ? '1' : '0';
}

// Prints what get returns for the pixels of each cell
static void print_cells(const char *format, const char *name, char (*get)(int x, int y)) {
    char line[160];
    int length = sceClibSnprintf(line, sizeof(line), "%s, %s:", format, name);
    for (int row = 0; row < CELLS; row++) {
        line[length++] = ' ';
        for (int column = 0; column < CELLS; column++) {
            char letter = get(column * CELL, row * CELL);
            for (int i = 0; i < CELL * CELL; i++) {
                if (get(column * CELL + i % CELL, row * CELL + i / CELL) != letter)
                    letter = '?';
            }
            line[length++] = letter;
        }
    }
    length += sceClibSnprintf(line + length, sizeof(line) - length, "\n");
    test_output(line, length);
}

static void begin(const SceGxmDepthStencilSurface *depth) {
    for (int i = 0; i < PIXELS; i++)
        pixels[i] = 0;
    render_begin_surface(target, NULL, &surface, depth, SIZE, SIZE);
}

static void end(const char *format, const char *name) {
    const int result = render_end_surface();
    if (result < 0)
        PRINTF(result, "%s, %s", format, name);
    else
        print_cells(format, name, letter_of);
}

static void set_mask(SceGxmStencilFunc func, float from, float to) {
    sceGxmSetFrontStencilFunc(render_context, func, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                              SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
    render_rect(mask_program, from, from, to, to, 0.5f, 0);
}

static void test_format(const struct format_case *c) {
    SceGxmDepthStencilSurface depth;
    const int error = sceGxmDepthStencilSurfaceInit(&depth, c->format, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, SIZE,
                                                    (void *)depth_memory,
                                                    c->format == SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M_S8 ? stencil_memory
                                                                                                       : NULL);
    if (error < 0) {
        PRINTF(error, "%s: make the depth surface", c->name);
        return;
    }
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    begin(&depth);
    set_mask(SCE_GXM_STENCIL_FUNC_NEVER, 0, SIZE);
    set_mask(SCE_GXM_STENCIL_FUNC_ALWAYS, 16, 48);
    end(c->name, "stored");
    print_cells(c->name, "memory", mask_of);

    sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    begin(&depth);
    render_rect(program, 0, 0, SIZE, SIZE, 0.5f, GREEN);
    end(c->name, "loaded");

    for (int i = 0; i < PIXELS; i++) {
        volatile unsigned int *sample = depth_of(i % SIZE, i / SIZE);
        *sample = i % SIZE < SIZE / 2 ? *sample & ~MASK_BIT : *sample | MASK_BIT;
    }
    begin(&depth);
    render_rect(program, 0, 0, SIZE, SIZE, 0.5f, GREEN);
    end(c->name, "loaded, changed by the CPU");
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, PIXELS * 4, &error);
    depth_memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, PIXELS * 4, &error);
    stencil_memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, PIXELS, &error);
    PRINT("make the memory", error);
    if (pixels == NULL || depth_memory == NULL || stencil_memory == NULL)
        test_exit();
    PRINT("make the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE,
                                 (void *)pixels));
    PRINT("make the render target", render_create_target(SIZE, SIZE, &target));
    program = render_color_program(NULL);
    mask_program = render_mask_update_program(&error);
    PRINT("make the mask update program", error);
    if (target == NULL || program == NULL || mask_program == NULL)
        test_exit();

    for (unsigned int i = 0; i < sizeof(formats) / sizeof(formats[0]); i++)
        test_format(&formats[i]);

    test_exit();
    return 0;
}
