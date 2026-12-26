// The smaller and the larger of two numbers in a shader, for 32 bit floats and for half floats, also when one is a NaN.
//
// Each program loads a and b with integer instructions and leaves min(a, b) and max(a, b) in its color. One for half
// floats leaves min(a, b), min(b, a), max(a, b) and max(b, a). Each one draws a pixel of a linear F16F16F16F16 surface
// with a HALF4 output, which stores the 64 bits of the color as they are.
// It prints the bits of each result. A NaN is printed as 7FFFFFFF or 7FFF whatever its bits are.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "shader_code.h"
#include "test.h"

#define WIDTH 32
#define HEIGHT 32
#define BLOCK_SIZE (64 * 1024)

// pa0 = min or max of pa2 and pa3, and the same in pa1
#define MIN_F32 0x08801082A0005041ull
#define MAX_F32 0x08801102A0006041ull

// The halves of pa0 and pa1 = min or max of the two halves of pa2, BA with the halves the other way around
#define MIN_F16_AB 0x10801082A0005041ull
#define MIN_F16_BA 0x10840102A024D041ull
#define MAX_F16_AB 0x10801202A0006041ull
#define MAX_F16_BA 0x10840402A024E041ull

typedef struct pair {
    const char *name;
    unsigned int a, b;
    unsigned short half_a, half_b;
} pair;

static const pair pairs[] = {
    { "1 and 2", 0x3F800000, 0x40000000, 0x3C00, 0x4000 },
    { "2 and 1", 0x40000000, 0x3F800000, 0x4000, 0x3C00 },
    { "-1 and 1", 0xBF800000, 0x3F800000, 0xBC00, 0x3C00 },
    { "NaN and 1", 0x7FC00000, 0x3F800000, 0x7E00, 0x3C00 },
    { "1 and NaN", 0x3F800000, 0x7FC00000, 0x3C00, 0x7E00 },
    { "-NaN and -1", 0xFFC00000, 0xBF800000, 0xFE00, 0xBC00 },
    { "-1 and -NaN", 0xBF800000, 0xFFC00000, 0xBC00, 0xFE00 },
    { "NaN and 30000", 0x7FC00000, 0x46EA6000, 0x7E00, 0x7753 },
    { "-30000 and NaN", 0xC6EA6000, 0x7FC00000, 0xF753, 0x7E00 },
    { "NaN and NaN", 0x7FC00000, 0x7FC00000, 0x7E00, 0x7E00 },
    { "30000 and 1", 0x46EA6000, 0x3F800000, 0x7753, 0x3C00 },
    { "-30000 and 1", 0xC6EA6000, 0x3F800000, 0xF753, 0x3C00 },
};
#define PAIRS ((int)(sizeof(pairs) / sizeof(pairs[0])))

static shader_code shaders[2][PAIRS];

static unsigned int without_nan_bits(unsigned int bits) {
    return (bits & 0x7FFFFFFF) > 0x7F800000 ? 0x7FFFFFFF : bits;
}

static unsigned int half_without_nan_bits(unsigned int bits) {
    return (bits & 0x7FFF) > 0x7C00 ? 0x7FFF : bits;
}

static SceGxmFragmentProgram *program(int half, int index, int *error) {
    shader_code *shader = &shaders[half][index];
    const pair *p = &pairs[index];
    shader_begin(shader);
    if (half) {
        shader_load(shader, 2, p->half_a | (unsigned int)p->half_b << 16);
        shader_add(shader, MIN_F16_AB);
        shader_add(shader, MIN_F16_BA);
        shader_add(shader, MAX_F16_AB);
        shader_add(shader, MAX_F16_BA);
        return shader_end(shader, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, error);
    }
    shader_load(shader, 2, p->a);
    shader_load(shader, 3, p->b);
    shader_add(shader, MIN_F32);
    shader_add(shader, MAX_F32);
    return shader_end(shader, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, error);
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
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    if (words == NULL || created < 0)
        test_exit();

    for (int half = 0; half < 2; half++) {
        const char *kind = half ? "half" : "float";
        memset(words, 0x5A, BLOCK_SIZE);
        SceGxmColorSurface surface;
        const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR,
                                                SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                                SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, WIDTH, HEIGHT, WIDTH, words);
        PRINTF(init, "%s: initialize the surface", kind);
        SceGxmFragmentProgram *programs[PAIRS];
        for (int i = 0; i < PAIRS; i++) {
            programs[i] = program(half, i, &error);
            if (programs[i] == NULL) {
                PRINTF(error, "%s: make the program of %s", kind, pairs[i].name);
                test_exit();
            }
        }
        const int begin = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
        if (begin >= 0) {
            for (int i = 0; i < PAIRS; i++)
                render_rect(programs[i], i, 0, i + 1, 1, 0.5f, 0xFFFFFFFF);
        }
        const int end = render_end_surface();
        PRINTF(begin < 0 ? begin : end, "%s: draw", kind);
        for (int i = 0; i < PAIRS; i++) {
            const unsigned int x = words[i * 2], y = words[i * 2 + 1];
            if (half) {
                PRINTF(half_without_nan_bits(x & 0xFFFF), "%s: min of %s", kind, pairs[i].name);
                PRINTF(half_without_nan_bits(x >> 16), "%s: min of %s, swapped", kind, pairs[i].name);
                PRINTF(half_without_nan_bits(y & 0xFFFF), "%s: max of %s", kind, pairs[i].name);
                PRINTF(half_without_nan_bits(y >> 16), "%s: max of %s, swapped", kind, pairs[i].name);
            } else {
                PRINTF(without_nan_bits(x), "%s: min of %s", kind, pairs[i].name);
                PRINTF(without_nan_bits(y), "%s: max of %s", kind, pairs[i].name);
            }
        }
    }
    test_exit();
    return 0;
}
