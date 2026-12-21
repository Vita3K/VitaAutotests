// Which values the reload of a touched tile changes for the signed, 16 bit, float and remaining
// packed color formats. The surface is linear, 32 by 32 pixels (one 32 by 32 tile) with a stride of
// 32, at the base of a 64 KiB USER_RW_UNCACHE block, with a render target of 32 by 32. Each format
// uses the output register format it lists, and a surface output register size of 64 bits for HALF4
// and FLOAT2 and 32 bits otherwise.
// Before each case the first 768 pixels get the values under test and the other pixels get 0. The
// values under test are first the special values for the pixel size, then for 1 byte pixels the
// pixel index, and for the larger ones words from the generator x = x * 1664525 + 1013904223 from
// x = 1, one word for each 4 bytes of a pixel, cut to the pixel size. The special values:
// - 2 byte pixels: 0x0000, 0x0001, 0x03FF, 0x0400, 0x3C00, 0x7BFF, 0x7C00, 0x7C01, 0x7E00, 0x7FFF,
//   0x8000, 0x8001, 0xFC00, 0xFE00, 0xFFFF
// - 4 byte pixels: 0x00000000, 0x00000001, 0x007FFFFF, 0x00800000, 0x3F800000, 0x7F7FFFFF,
//   0x7F800000, 0x7F800001, 0x7FC00000, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFF800000,
//   0xFFC00000, 0xFFFFFFFF, and the 2 byte special values in both halves
// - 8 byte pixels: the 4 byte special values in both words
// Then one scene touches the tile without drawing over any of those values: one draw over the whole
// surface with every channel masked out, when the masked program can be made with the output
// register format, else a gray 0xFF808080 rectangle from (28, 28) to (32, 32), where no value under
// test is. For each format it prints the init result, the program it drew with, the render result,
// how many of the 768 values changed, and the first 16 changes in pixel order with the old value in
// the label and the new one as the value, as the pixel's bytes read as a little endian number, the
// low and the high word for 8 byte pixels. Every value is read after the scene ended and before the
// format prints anything.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 32
#define PIXELS (SIZE * SIZE)
#define TESTED 768
#define BLOCK_SIZE (64 * 1024)
#define MAX_REPORTED 16

enum {
    OUT_UCHAR4,
    OUT_CHAR4,
    OUT_USHORT2,
    OUT_SHORT2,
    OUT_HALF4,
    OUT_HALF2,
    OUT_FLOAT2,
    OUT_FLOAT,
    OUT_COUNT,
};

static const SceGxmOutputRegisterFormat outputs[OUT_COUNT] = {
    SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_OUTPUT_REGISTER_FORMAT_CHAR4, SCE_GXM_OUTPUT_REGISTER_FORMAT_USHORT2,
    SCE_GXM_OUTPUT_REGISTER_FORMAT_SHORT2, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF2,
    SCE_GXM_OUTPUT_REGISTER_FORMAT_FLOAT2, SCE_GXM_OUTPUT_REGISTER_FORMAT_FLOAT,
};
static const char *const output_names[OUT_COUNT] = { "UCHAR4", "CHAR4", "USHORT2", "SHORT2",
                                                     "HALF4",  "HALF2", "FLOAT2",  "FLOAT" };

struct format_case {
    const char *name;
    SceGxmColorFormat format;
    unsigned int bytes;
    int output;
};

#define FORMAT(f, bytes, output) { #f, SCE_GXM_COLOR_FORMAT_##f, bytes, output }

static const struct format_case formats[] = {
    FORMAT(U8_A, 1, OUT_UCHAR4),
    FORMAT(U8U3U3U2_ARGB, 2, OUT_UCHAR4),
    FORMAT(U5U5U5U1_RGBA, 2, OUT_UCHAR4),
    FORMAT(U10U10U10U2_RGBA, 4, OUT_HALF4),
    FORMAT(S8_R, 1, OUT_CHAR4),
    FORMAT(S8S8_GR, 2, OUT_CHAR4),
    FORMAT(S8S8S8S8_ABGR, 4, OUT_CHAR4),
    FORMAT(U6S5S5_BGR, 2, OUT_CHAR4),
    FORMAT(U16_R, 2, OUT_USHORT2),
    FORMAT(U16U16_GR, 4, OUT_USHORT2),
    FORMAT(S16_R, 2, OUT_SHORT2),
    FORMAT(S16S16_GR, 4, OUT_SHORT2),
    FORMAT(F16_R, 2, OUT_HALF2),
    FORMAT(F16F16_GR, 4, OUT_HALF2),
    FORMAT(F16F16F16F16_ABGR, 8, OUT_HALF4),
    FORMAT(F32_R, 4, OUT_FLOAT),
    FORMAT(F32F32_GR, 8, OUT_FLOAT2),
    FORMAT(F11F11F10_RGB, 4, OUT_HALF4),
    FORMAT(U2F10F10F10_ABGR, 4, OUT_HALF4),
};

#define FORMAT_COUNT (int)(sizeof(formats) / sizeof(formats[0]))

static const unsigned short specials16[] = { 0x0000, 0x0001, 0x03FF, 0x0400, 0x3C00, 0x7BFF, 0x7C00, 0x7C01,
                                             0x7E00, 0x7FFF, 0x8000, 0x8001, 0xFC00, 0xFE00, 0xFFFF };
static const unsigned int specials32[] = { 0x00000000, 0x00000001, 0x007FFFFF, 0x00800000, 0x3F800000,
                                           0x7F7FFFFF, 0x7F800000, 0x7F800001, 0x7FC00000, 0x7FFFFFFF,
                                           0x80000000, 0x80000001, 0xFF800000, 0xFFC00000, 0xFFFFFFFF };

#define COUNT(a) (int)(sizeof(a) / sizeof((a)[0]))

static volatile unsigned char *bytes;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *programs[OUT_COUNT];
static SceGxmFragmentProgram *masked_programs[OUT_COUNT];
// The values under test as they were written, up to 8 bytes a pixel
static unsigned int written[TESTED][2];
static unsigned int now[TESTED][2];

static void store(unsigned int pixel, unsigned int size, const unsigned int value[2]) {
    for (unsigned int b = 0; b < size; b++)
        bytes[pixel * size + b] = (value[b / 4] >> (8 * (b % 4))) & 0xFF;
}

static void load(unsigned int pixel, unsigned int size, unsigned int value[2]) {
    value[0] = 0;
    value[1] = 0;
    for (unsigned int b = 0; b < size; b++)
        value[b / 4] |= (unsigned int)bytes[pixel * size + b] << (8 * (b % 4));
}

static void make_values(unsigned int size) {
    unsigned int x = 1;
    for (int i = 0; i < TESTED; i++) {
        unsigned int *v = written[i];
        v[0] = 0;
        v[1] = 0;
        if (size == 2 && i < COUNT(specials16)) {
            v[0] = specials16[i];
        } else if (size == 4 && i < COUNT(specials32)) {
            v[0] = specials32[i];
        } else if (size == 4 && i < COUNT(specials32) + COUNT(specials16)) {
            const unsigned int s = specials16[i - COUNT(specials32)];
            v[0] = s | (s << 16);
        } else if (size == 8 && i < COUNT(specials32)) {
            v[0] = specials32[i];
            v[1] = specials32[i];
        } else if (size == 1) {
            v[0] = i & 0xFF;
        } else {
            for (unsigned int w = 0; w < (size + 3) / 4; w++) {
                x = x * 1664525u + 1013904223u;
                v[w] = size == 2 ? x & 0xFFFF : x;
            }
        }
    }
}

static void run_case(const struct format_case *fc) {
    for (unsigned int i = 0; i < BLOCK_SIZE; i++)
        bytes[i] = 0;
    make_values(fc->bytes);
    for (int i = 0; i < TESTED; i++)
        store(i, fc->bytes, written[i]);

    const int wide = fc->output == OUT_HALF4 || fc->output == OUT_FLOAT2;
    SceGxmColorSurface surface;
    const int init = sceGxmColorSurfaceInit(&surface, fc->format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                            wide ? SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT : SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                            SIZE, SIZE, SIZE, (void *)bytes);
    if (init < 0) {
        PRINTF(init, "%s with %s: init", fc->name, output_names[fc->output]);
        return;
    }
    SceGxmFragmentProgram *masked = masked_programs[fc->output];
    const int begin = render_begin_surface(target, NULL, &surface, NULL, SIZE, SIZE);
    if (begin >= 0) {
        if (masked != NULL)
            render_rect(masked, 0, 0, SIZE, SIZE, 0.5f, 0xFF808080);
        else
            render_rect(programs[fc->output], 28, 28, SIZE, SIZE, 0.5f, 0xFF808080);
    }
    const int result = render_end_surface();
    for (int i = 0; i < TESTED; i++)
        load(i, fc->bytes, now[i]);

    PRINTF(init, "%s with %s: init", fc->name, output_names[fc->output]);
    char line[96];
    const int len = sceClibSnprintf(line, sizeof(line), "%s: drew with the %s program\n", fc->name,
                                    masked != NULL ? "masked" : "gray");
    test_output(line, len < (int)sizeof(line) ? len : (int)sizeof(line) - 1);
    PRINTF(begin < 0 ? begin : result, "%s: render", fc->name);
    if (begin < 0 || result < 0)
        return;
    int changed = 0;
    for (int i = 0; i < TESTED; i++) {
        if (now[i][0] == written[i][0] && now[i][1] == written[i][1])
            continue;
        if (changed < MAX_REPORTED) {
            if (fc->bytes <= 4) {
                PRINTF(now[i][0], "%s: pixel %d was %08X", fc->name, i, written[i][0]);
            } else {
                PRINTF(now[i][0], "%s: pixel %d was %08X %08X, low word", fc->name, i, written[i][1], written[i][0]);
                PRINTF(now[i][1], "%s: pixel %d was %08X %08X, high word", fc->name, i, written[i][1], written[i][0]);
            }
        }
        changed++;
    }
    PRINTF(changed, "%s: values changed", fc->name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    bytes = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the surface memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    if (bytes == NULL || created < 0)
        test_exit();
    static const SceGxmBlendInfo masked = { SCE_GXM_COLOR_MASK_NONE,  SCE_GXM_BLEND_FUNC_NONE,
                                            SCE_GXM_BLEND_FUNC_NONE,  SCE_GXM_BLEND_FACTOR_ONE,
                                            SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE,
                                            SCE_GXM_BLEND_FACTOR_ZERO };
    for (int o = 0; o < OUT_COUNT; o++) {
        programs[o] = render_color_program_output(NULL, outputs[o], &error);
        PRINTF(error, "make the %s color program", output_names[o]);
        if (programs[o] == NULL)
            test_exit();
        masked_programs[o] = render_color_program_output(&masked, outputs[o], &error);
        PRINTF(error, "make the %s masked program", output_names[o]);
    }
    for (int f = 0; f < FORMAT_COUNT; f++)
        run_case(&formats[f]);
    test_exit();
    return 0;
}
