// The constants a shader reads without a uniform, as half floats. The GPU has 64 constants of 64 bits, and an
// instruction on half floats sees each as four halves. The test leaves out 50 to 55, which no program should use.
//
// Each program is color_f with its last instruction, which packs the vertex color, replaced by a move of the four
// halves of one constant to the color output. It draws one column of a linear F16F16F16F16 surface, 64 by 4 pixels,
// with a HALF4 output, so the surface holds the bits of the constant. Column i is constant i.
// It prints the bits of each constant as two words, y in the high half of the first and w in that of the second. A NaN
// is printed as 7FFF whatever its bits are.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "test.h"

#define CONSTANTS 64
#define ROWS 4
#define BLOCK_SIZE (64 * 1024)
#define PROGRAM_SIZE 512

// Where the program header has the count of instructions, and the offset of the first one from that field
#define INSTRUCTION_COUNT 0x3C
#define INSTRUCTIONS_OFFSET 0x40

// VMOV.F16 pa0.xyzw = constant 0. The number of the constant starts at bit 6.
#define MOVE_CONSTANT 0x3882042245000000ull

static unsigned char fragments[CONSTANTS][PROGRAM_SIZE] __attribute__((aligned(16)));

static int reserved(int constant) {
    return constant >= 50 && constant <= 55;
}

static SceGxmFragmentProgram *constant_program(int constant, int *error) {
    unsigned char *fragment = fragments[constant];
    memcpy(fragment, color_f_gxp, sceGxmProgramGetSize(color_f_gxp));
    unsigned int count, offset;
    memcpy(&count, fragment + INSTRUCTION_COUNT, sizeof(count));
    memcpy(&offset, fragment + INSTRUCTIONS_OFFSET, sizeof(offset));
    const unsigned long long move = MOVE_CONSTANT | ((unsigned long long)constant << 6);
    memcpy(fragment + INSTRUCTIONS_OFFSET + offset + (count - 1) * sizeof(move), &move, sizeof(move));
    return render_color_program_from((const SceGxmProgram *)fragment, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, error);
}

// The two halves of word, where every NaN has the same bits
static unsigned int without_nan_bits(unsigned int word) {
    if ((word & 0x7FFF) > 0x7C00)
        word = (word & 0xFFFF0000) | 0x7FFF;
    if ((word >> 16 & 0x7FFF) > 0x7C00)
        word = (word & 0xFFFF) | 0x7FFF0000;
    return word;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    unsigned int *words = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the surface memory", error);
    SceGxmRenderTarget *target;
    const int created = render_create_target(CONSTANTS, ROWS, &target);
    PRINT("create the render target", created);
    if (words == NULL || created < 0)
        test_exit();
    memset(words, 0x5A, BLOCK_SIZE);

    SceGxmColorSurface surface;
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR,
                                            SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                            SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, CONSTANTS, ROWS, CONSTANTS, words);
    PRINT("initialize the surface", init);

    SceGxmFragmentProgram *programs[CONSTANTS];
    for (int i = 0; i < CONSTANTS; i++) {
        if (reserved(i))
            continue;
        programs[i] = constant_program(i, &error);
        if (programs[i] == NULL) {
            PRINTF(error, "make the program of constant %d", i);
            test_exit();
        }
    }

    const int begin = render_begin_surface(target, NULL, &surface, NULL, CONSTANTS, ROWS);
    if (begin >= 0) {
        for (int i = 0; i < CONSTANTS; i++) {
            if (!reserved(i))
                render_rect(programs[i], i, 0, i + 1, ROWS, 0.5f, 0xFFFFFFFF);
        }
    }
    const int end = render_end_surface();
    PRINT("draw the constants", begin < 0 ? begin : end);

    for (int i = 0; i < CONSTANTS; i++) {
        if (reserved(i))
            continue;
        PRINTF(without_nan_bits(words[i * 2]), "constant %d: y and x", i);
        PRINTF(without_nan_bits(words[i * 2 + 1]), "constant %d: w and z", i);
    }
    test_exit();
    return 0;
}
