// The negative of a number in a shader, for 32 bit floats and for half floats. A 0 has a sign too, and it decides
// between infinity and minus infinity in a division.
//
// Each program loads a and b with integer instructions and leaves one result in its color. It draws a pixel of a linear
// F16F16F16F16 surface with a HALF4 output, which stores the bits of the color as they are. The lines have the bits of
// the half floats, and the first 12 bits of the others: the sign, the exponent and three bits of the fraction. All bits
// of an infinity would be a half float that is not a number.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "shader_code.h"
#include "test.h"

#define WIDTH 32
#define HEIGHT 32
#define BLOCK_SIZE (64 * 1024)
// No result has these bits
#define CLEARED 0x5A5A5A5A
// pa0 >>= 20
#define KEEP_FIRST_BITS 0x68810002A0000014ull

typedef struct number {
    const char *name;
    unsigned int bits;
    unsigned short half_bits;
} number;

static const number numbers[] = {
    { "0", 0x00000000, 0x0000 },
    { "-0", 0x80000000, 0x8000 },
    { "2", 0x40000000, 0x4000 },
    { "-2", 0xC0000000, 0xC000 },
};
#define NUMBERS ((int)(sizeof(numbers) / sizeof(numbers[0])))

// code: pa0 = the result, with a in pa2 and b in pa3
// half_code: the lower half of pa0 = the result, with a in the lower half of pa2 and b in the upper one
typedef struct operation {
    const char *name;
    unsigned long long code, half_code;
    number b;
} operation;

static const operation operations[] = {
    { "1 / a", 0x3080000280000081ull, 0x30A0008280000081ull, { "1", 0x3F800000, 0x3C00 } },
    { "1 / -a", 0x3080002280000081ull, 0x30A000A280000081ull, { "1", 0x3F800000, 0x3C00 } },
    { "1 / -|a|", 0x3080006280000081ull, 0x30A000E280000081ull, { "1", 0x3F800000, 0x3C00 } },
    { "-a * b", 0x088010A2A0000041ull, 0x108010A2A0000041ull, { "1", 0x3F800000, 0x3C00 } },
    { "-a + b", 0x088010A2A0001041ull, 0x108010A2A0001041ull, { "-0", 0x80000000, 0x8000 } },
};
#define OPERATIONS ((int)(sizeof(operations) / sizeof(operations[0])))

static void check(const char *step, int result) {
    if (result >= 0)
        return;
    PRINT(step, result);
    test_exit();
}

static SceGxmFragmentProgram *make_program(const operation *op, const number *a, int half) {
    static shader_code shaders[2 * OPERATIONS * NUMBERS];
    static int count;
    shader_code *const shader = &shaders[count++];
    shader_begin(shader);
    if (half) {
        shader_load(shader, 2, a->half_bits | (unsigned int)op->b.half_bits << 16);
        shader_add(shader, op->half_code);
    } else {
        shader_load(shader, 2, a->bits);
        shader_load(shader, 3, op->b.bits);
        shader_add(shader, op->code);
        shader_add(shader, KEEP_FIRST_BITS);
    }
    int error = 0;
    SceGxmFragmentProgram *program = shader_end(shader, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    check("make a program", error);
    return program;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned int *words = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    check("allocate the surface", error);
    SceGxmRenderTarget *target;
    check("create the render target", render_create_target(WIDTH, HEIGHT, &target));
    SceGxmColorSurface surface;
    check("init the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, WIDTH, HEIGHT,
                                 WIDTH, (void *)words));

    // A column for each number, and a row for each operation
    for (int half = 0; half < 2; half++) {
        SceGxmFragmentProgram *programs[OPERATIONS][NUMBERS];
        for (int row = 0; row < OPERATIONS; row++) {
            for (int column = 0; column < NUMBERS; column++)
                programs[row][column] = make_program(&operations[row], &numbers[column], half);
        }
        for (int i = 0; i < WIDTH * HEIGHT * 2; i++)
            words[i] = CLEARED;
        check("begin the scene", render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT));
        for (int row = 0; row < OPERATIONS; row++) {
            for (int column = 0; column < NUMBERS; column++)
                render_rect(programs[row][column], column, row, column + 1, row + 1, 0.5f, 0xFFFFFFFF);
        }
        check("end the scene", render_end_surface());
        for (int row = 0; row < OPERATIONS; row++) {
            for (int column = 0; column < NUMBERS; column++) {
                const unsigned int bits = words[(row * WIDTH + column) * 2];
                PRINTF(half ? bits & 0xFFFF : bits, "%s: %s, a = %s, b = %s", half ? "half" : "float",
                       operations[row].name, numbers[column].name, operations[row].b.name);
            }
        }
    }
    test_exit();
    return 0;
}
