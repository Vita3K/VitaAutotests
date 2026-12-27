// How a shader turns a float into an integer of 8 or 16 bits: what it does with a fraction, and with values the integer
// can't hold. First without scaling, then with 1 scaled to the largest integer, as for a color.
//
// Each program loads a value with integer instructions, packs it to an unsigned and to a signed integer, and unpacks
// both to 32 bit floats, which are its color. One group is for 16 bit integers and one for 8 bit integers, both from
// 32 bit floats and from half floats. Each program draws a pixel of a linear F16F16F16F16 surface with a HALF4 output,
// which stores the 64 bits of the color as they are.
// It prints both integers for each value. Last, the same scaled values are packed to fixed point with 10 bits, where 1
// is 255, and the test prints these bits.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "shader_code.h"
#include "test.h"

#define WIDTH 32
#define HEIGHT 32
#define BLOCK_SIZE (64 * 1024)

// pa3 = the first float or half of pa2 as an integer. The type goes in from bit 38.
#define PACK_FLOAT 0x40800C06A0600100ull
#define PACK_HALF 0x40800A06A0600100ull
#define TO_TYPE(type) ((unsigned long long)(type) << 38)
#define SCALED (1ull << 18)
// The lowest 10 bits of pa0 = the first float or half of pa2 as fixed point from -2 to 2
#define PACK_FIXED_FLOAT 0x40800DC6A0000100ull
#define PACK_FIXED_HALF 0x40800BC6A0000100ull
// pa0 or pa1 = the first integer of pa3 as a float. The type goes in from bit 41.
#define UNPACK_FIRST 0x40800186A0000180ull
#define UNPACK_SECOND 0x40800186A0200180ull
#define FROM_TYPE(type) ((unsigned long long)(type) << 41)

enum { TYPE_U8 = 0, TYPE_S8 = 1, TYPE_U16 = 3, TYPE_S16 = 4 };

typedef struct value {
    const char *name;
    unsigned int bits;
    unsigned short half;
} value;

static const value values[] = {
    { "0.25", 0x3E800000, 0x3400 },      { "0.5", 0x3F000000, 0x3800 },      { "0.75", 0x3F400000, 0x3A00 },
    { "1.25", 0x3FA00000, 0x3D00 },      { "1.5", 0x3FC00000, 0x3E00 },      { "2.5", 0x40200000, 0x4100 },
    { "2.75", 0x40300000, 0x4180 },      { "3.5", 0x40600000, 0x4300 },      { "-0.25", 0xBE800000, 0xB400 },
    { "-0.5", 0xBF000000, 0xB800 },      { "-0.75", 0xBF400000, 0xBA00 },    { "-1.5", 0xBFC00000, 0xBE00 },
    { "-2.5", 0xC0200000, 0xC100 },      { "127.5", 0x42FF0000, 0x57F8 },    { "255.5", 0x437F8000, 0x5BFC },
    { "300", 0x43960000, 0x5CB0 },       { "-300", 0xC3960000, 0xDCB0 },     { "40000", 0x471C4000, 0x78E2 },
    { "-40000", 0xC71C4000, 0xF8E2 },    { "infinity", 0x7F800000, 0x7C00 }, { "-infinity", 0xFF800000, 0xFC00 },
    { "NaN", 0x7FC00000, 0x7E00 },
};
#define VALUES ((int)(sizeof(values) / sizeof(values[0])))

// None of them is so close to the middle between two integers that the precision of the scaling counts
static const value scaled_values[] = {
    { "0.2", 0x3E4CCCCD, 0x3266 }, { "0.35", 0x3EB33333, 0x359A }, { "0.5", 0x3F000000, 0x3800 },
    { "1", 0x3F800000, 0x3C00 }, { "1.5", 0x3FC00000, 0x3E00 }, { "300", 0x43960000, 0x5CB0 },
    { "-0.2", 0xBE4CCCCD, 0xB266 }, { "-0.35", 0xBEB33333, 0xB59A }, { "-0.5", 0xBF000000, 0xB800 },
    { "-1", 0xBF800000, 0xBC00 }, { "-1.5", 0xBFC00000, 0xBE00 }, { "infinity", 0x7F800000, 0x7C00 },
    { "-infinity", 0xFF800000, 0xFC00 }, { "NaN", 0x7FC00000, 0x7E00 },
};
#define SCALED_VALUES ((int)(sizeof(scaled_values) / sizeof(scaled_values[0])))

static shader_code shaders[8][VALUES], fixed_shaders[2][SCALED_VALUES];

static SceGxmFragmentProgram *program(int half, int scaled, int is_unsigned, int is_signed, shader_code *shader,
                                      const value *v, int *error) {
    const unsigned long long pack = (half ? PACK_HALF : PACK_FLOAT) | (scaled ? SCALED : 0);
    shader_begin(shader);
    shader_load(shader, 2, half ? v->half : v->bits);
    shader_add(shader, pack | TO_TYPE(is_unsigned));
    shader_add(shader, UNPACK_FIRST | FROM_TYPE(is_unsigned));
    shader_add(shader, pack | TO_TYPE(is_signed));
    shader_add(shader, UNPACK_SECOND | FROM_TYPE(is_signed));
    return shader_end(shader, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, error);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    float *numbers = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the surface memory", error);
    SceGxmRenderTarget *target;
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    if (numbers == NULL || created < 0)
        test_exit();
    SceGxmColorSurface surface;
    const int init = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR,
                                            SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                            SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, WIDTH, HEIGHT, WIDTH, numbers);
    PRINT("initialize the surface", init);

    for (int group = 0; group < 8; group++) {
        const int half = group & 1, bytes = group >> 1 & 1, scaled = group >> 2;
        const char *from = half ? (scaled ? "scaled half" : "half") : (scaled ? "scaled float" : "float");
        const int bits = bytes ? 8 : 16;
        const value *v = scaled ? scaled_values : values;
        const int count = scaled ? SCALED_VALUES : VALUES;
        SceGxmFragmentProgram *programs[VALUES];
        for (int i = 0; i < count; i++) {
            programs[i] = program(half, scaled, bytes ? TYPE_U8 : TYPE_U16, bytes ? TYPE_S8 : TYPE_S16,
                                  &shaders[group][i], &v[i], &error);
            if (programs[i] == NULL) {
                PRINTF(error, "%s to %d bits: make the program of %s", from, bits, v[i].name);
                test_exit();
            }
        }
        memset(numbers, 0x5A, BLOCK_SIZE);
        const int begin = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
        if (begin >= 0) {
            for (int i = 0; i < count; i++)
                render_rect(programs[i], i, 0, i + 1, 1, 0.5f, 0xFFFFFFFF);
        }
        const int end = render_end_surface();
        PRINTF(begin < 0 ? begin : end, "%s to %d bits: draw", from, bits);
        for (int i = 0; i < count; i++) {
            PRINTF((int)numbers[i * 2], "%s to unsigned %d bits: %s", from, bits, v[i].name);
            PRINTF((int)numbers[i * 2 + 1], "%s to signed %d bits: %s", from, bits, v[i].name);
        }
    }
    for (int half = 0; half < 2; half++) {
        const char *from = half ? "half" : "float";
        SceGxmFragmentProgram *programs[SCALED_VALUES];
        for (int i = 0; i < SCALED_VALUES; i++) {
            const value *v = &scaled_values[i];
            shader_code *shader = &fixed_shaders[half][i];
            shader_begin(shader);
            shader_load(shader, 2, half ? v->half : v->bits);
            // The bits above the value make it a normal half float
            shader_load(shader, 0, 0x3C003C00);
            shader_load(shader, 1, 0x3C003C00);
            shader_add(shader, (half ? PACK_FIXED_HALF : PACK_FIXED_FLOAT) | SCALED);
            programs[i] = shader_end(shader, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
            if (programs[i] == NULL) {
                PRINTF(error, "%s to fixed point: make the program of %s", from, v->name);
                test_exit();
            }
        }
        memset(numbers, 0x5A, BLOCK_SIZE);
        const int begin = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
        if (begin >= 0) {
            for (int i = 0; i < SCALED_VALUES; i++)
                render_rect(programs[i], i, 0, i + 1, 1, 0.5f, 0xFFFFFFFF);
        }
        const int end = render_end_surface();
        PRINTF(begin < 0 ? begin : end, "%s to fixed point: draw", from);
        for (int i = 0; i < SCALED_VALUES; i++) {
            PRINTF(((const volatile unsigned int *)numbers)[i * 2] & 0x3FF, "%s to fixed point: %s", from,
                   scaled_values[i].name);
        }
    }
    test_exit();
    return 0;
}
