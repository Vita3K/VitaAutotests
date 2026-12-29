// Which fragment programs blend as the blend info says that they were made with, and which ones ignore it.
//
// The surface is linear A8B8G8R8 and starts with one color. Each cell of 8 by 8 pixels gets a draw with a
// program of its own. A row has one kind of program:
// - "color": the shader has a color output, so its program blends
// - "own output": the shader writes the output registers itself, so it takes care of the color alone
// - "own output, reads": the same, with an XOR of the color that is in the output registers already
// - "no color": the shader has no color output, so the surface keeps its color
// A column has one blend info: none, both colors added, only red written, no channel written, and one
// that keeps the color of the surface. The test prints the color of each cell.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "shader_code.h"
#include "test.h"

#define CELL 8
#define COLUMNS 5
#define ROWS 4
#define STRIDE 64
#define SIZE 64

#define BACKGROUND 0x40302010u
#define COLOR 0x80604020u

// The program header: the flags, and where it has the offset of the block with the type and the count of the outputs
#define SHADER_FLAGS 0x14
#define SHADER_FLAG_OWN_OUTPUT 0x2040
#define SHADER_FLAG_READS_OUTPUT 0x80
#define SHADER_FLAG_NO_COLOR 0x10000
#define SHADER_VARYINGS 0x2C
#define SHADER_OUTPUT_TYPE 10
#define SHADER_OUTPUT_COUNT 11

enum { ADD, RED_ONLY, NO_CHANNEL, KEEP };

static const char *const row_names[ROWS] = { "color", "own output", "own output, reads", "no color" };
static const char *const column_names[COLUMNS] = { "none", "add", "red only", "no channel", "keep" };

static shader_code own_output, reads_output, no_color;

static void set_flags(unsigned char *program, unsigned int added) {
    unsigned int flags;
    memcpy(&flags, program + SHADER_FLAGS, sizeof(flags));
    flags |= added;
    memcpy(program + SHADER_FLAGS, &flags, sizeof(flags));
}

// The shader of the colored draws up to where it writes its color, with COLOR as four bytes in pa0
static void begin_color(shader_code *shader) {
    shader_begin(shader);
    shader_load(shader, 0, COLOR);
}

// Tells that the shader writes the output registers itself, with four bytes
static void end_own_output(shader_code *shader, unsigned int more_flags) {
    shader_make(shader);
    set_flags(shader->program, SHADER_FLAG_OWN_OUTPUT | more_flags);
    unsigned int varyings;
    memcpy(&varyings, shader->program + SHADER_VARYINGS, sizeof(varyings));
    varyings += SHADER_VARYINGS;
    shader->program[varyings + SHADER_OUTPUT_TYPE] = SCE_GXM_PARAMETER_TYPE_U8;
    shader->program[varyings + SHADER_OUTPUT_COUNT] = 4;
}

static void make_shaders(void) {
    begin_color(&own_output);
    shader_add(&own_output, 0x50810009A0000000ull); // o0 = pa0 | 0
    end_own_output(&own_output, 0);

    begin_color(&reads_output);
    shader_add(&reads_output, 0x5880000160000000ull); // o0 = o0 ^ pa0
    end_own_output(&reads_output, SHADER_FLAG_READS_OUTPUT);

    begin_color(&no_color);
    shader_make(&no_color);
    set_flags(no_color.program, SHADER_FLAG_NO_COLOR);
}

static SceGxmBlendInfo blend_infos[COLUMNS - 1];

static void make_blend_infos(void) {
    for (int i = 0; i < COLUMNS - 1; i++) {
        SceGxmBlendInfo *const blend = &blend_infos[i];
        blend->colorMask = SCE_GXM_COLOR_MASK_ALL;
        blend->colorFunc = SCE_GXM_BLEND_FUNC_NONE;
        blend->alphaFunc = SCE_GXM_BLEND_FUNC_NONE;
        blend->colorSrc = blend->alphaSrc = SCE_GXM_BLEND_FACTOR_ONE;
        blend->colorDst = blend->alphaDst = SCE_GXM_BLEND_FACTOR_ZERO;
    }
    blend_infos[ADD].colorFunc = blend_infos[ADD].alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
    blend_infos[ADD].colorDst = blend_infos[ADD].alphaDst = SCE_GXM_BLEND_FACTOR_ONE;
    blend_infos[RED_ONLY].colorMask = SCE_GXM_COLOR_MASK_R;
    blend_infos[NO_CHANNEL].colorMask = SCE_GXM_COLOR_MASK_NONE;
    blend_infos[KEEP].colorFunc = blend_infos[KEEP].alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
    blend_infos[KEEP].colorSrc = blend_infos[KEEP].alphaSrc = SCE_GXM_BLEND_FACTOR_ZERO;
    blend_infos[KEEP].colorDst = blend_infos[KEEP].alphaDst = SCE_GXM_BLEND_FACTOR_ONE;
}

static const SceGxmProgram *shader_of_row(int row) {
    switch (row) {
    case 0:
        return color_f_gxp;
    case 1:
        return (const SceGxmProgram *)own_output.program;
    case 2:
        return (const SceGxmProgram *)reads_output.program;
    default:
        return (const SceGxmProgram *)no_color.program;
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    make_shaders();
    make_blend_infos();
    static SceGxmFragmentProgram *programs[ROWS][COLUMNS];
    int error = 0, first_error = 0;
    for (int row = 0; row < ROWS; row++) {
        for (int column = 0; column < COLUMNS; column++) {
            const SceGxmBlendInfo *const blend = column == 0 ? NULL : &blend_infos[column - 1];
            programs[row][column] = render_color_program_blend_from(
                shader_of_row(row), blend, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
            if (error < 0 && first_error == 0)
                first_error = error;
        }
    }
    PRINT("make the programs", first_error);

    SceGxmRenderTarget *target = NULL;
    PRINT("create the render target", render_create_target(SIZE, SIZE, &target));
    volatile unsigned int *const pixels
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, STRIDE * SIZE * 4, &error);
    PRINT("allocate the color surface", error);
    if (first_error < 0 || target == NULL || pixels == NULL)
        test_exit();

    SceGxmColorSurface surface;
    PRINT("initialize the color surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                 STRIDE, (void *)pixels));
    for (int i = 0; i < STRIDE * SIZE; i++)
        pixels[i] = 0;

    PRINT("begin the scene", render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE));
    render_clear(BACKGROUND);
    for (int row = 0; row < ROWS; row++)
        for (int column = 0; column < COLUMNS; column++)
            render_rect(programs[row][column], column * CELL, row * CELL, (column + 1) * CELL, (row + 1) * CELL, 0.5f,
                        COLOR);
    PRINT("end the scene", render_end_surface());

    for (int row = 0; row < ROWS; row++) {
        for (int column = 0; column < COLUMNS; column++) {
            const volatile unsigned int *const cell = &pixels[row * CELL * STRIDE + column * CELL];
            int same = 1;
            for (int y = 0; y < CELL; y++)
                for (int x = 0; x < CELL; x++)
                    same &= cell[y * STRIDE + x] == cell[0];
            char line[128];
            const int length = sceClibSnprintf(line, sizeof(line), "%s, blend info %s: 0x%08X%s\n", row_names[row],
                                               column_names[column], cell[0], same ? "" : ", but not everywhere");
            test_output(line, length);
        }
    }
    PRINT("outside of the cells", pixels[ROWS * CELL * STRIDE]);
    test_exit();
    return 0;
}
