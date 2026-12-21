// What a scene stores for drawn colors in the color formats that render_surface_formats doesn't cover:
// signed, 16 bit, float, shared exponent and 10 and 11 bit float formats, and the remaining 8 bit
// and packed orders. Each format is drawn with the fragment program output register format it lists,
// made with render_color_program_output, and a surface output register size of 64 bits for HALF4 and
// FLOAT2 and 32 bits otherwise. The surface is linear, 16 by 1 pixels with a stride of 16, at the base
// of a 64 KiB USER_RW_UNCACHE block filled with 0x5A bytes before the scene, with a render target of
// 16 by 1. The vertex colors are 8 bit unsigned normalized, so the program sees k/255 for each
// channel. Pixel i is a rectangle from (i, 0) to (i + 1, 1) whose red, green, blue and alpha are
// values[i], values[(i + 3) % 12], values[(i + 6) % 12] and values[(i + 9) % 12], for the 12 values
// of values[] and i from 0 to 11.
// For each format it prints the init result and, when the init worked, the render result and the
// bytes of each pixel as a little endian word, two words for 8 byte pixels.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 16
#define HEIGHT 1
#define BLOCK_SIZE (64 * 1024)
#define FILL_WORD 0x5A5A5A5Au
#define PIXELS_DRAWN 12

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
    FORMAT(U8U8_RG, 2, OUT_UCHAR4),
    FORMAT(U8U8_RA, 2, OUT_UCHAR4),
    FORMAT(U8U8_AR, 2, OUT_UCHAR4),
    FORMAT(U8U8U8_RGB, 3, OUT_UCHAR4),
    FORMAT(U8U3U3U2_ARGB, 2, OUT_UCHAR4),
    FORMAT(U5U5U5U1_RGBA, 2, OUT_UCHAR4),
    FORMAT(U4U4U4U4_RGBA, 2, OUT_UCHAR4),
    FORMAT(U10U10U10U2_RGBA, 4, OUT_HALF4),
    FORMAT(S8_R, 1, OUT_CHAR4),
    FORMAT(S8_A, 1, OUT_CHAR4),
    FORMAT(S8S8_GR, 2, OUT_CHAR4),
    FORMAT(S8S8S8S8_ABGR, 4, OUT_CHAR4),
    FORMAT(U8S8S8U8_ABGR, 4, OUT_CHAR4),
    FORMAT(U6S5S5_BGR, 2, OUT_CHAR4),
    FORMAT(U16_R, 2, OUT_USHORT2),
    FORMAT(U16U16_GR, 4, OUT_USHORT2),
    FORMAT(S16_R, 2, OUT_SHORT2),
    FORMAT(S16S16_GR, 4, OUT_SHORT2),
    FORMAT(F16_R, 2, OUT_HALF2),
    FORMAT(F16_G, 2, OUT_HALF2),
    FORMAT(F16F16_GR, 4, OUT_HALF2),
    FORMAT(F16F16_RG, 4, OUT_HALF2),
    FORMAT(F16F16F16F16_ABGR, 8, OUT_HALF4),
    FORMAT(F32_R, 4, OUT_FLOAT),
    FORMAT(F32F32_GR, 8, OUT_FLOAT2),
    FORMAT(SE5M9M9M9_BGR, 4, OUT_HALF4),
    FORMAT(F11F11F10_RGB, 4, OUT_HALF4),
    FORMAT(U2F10F10F10_ABGR, 4, OUT_HALF4),
};

#define FORMAT_COUNT (int)(sizeof(formats) / sizeof(formats[0]))

static const unsigned int values[PIXELS_DRAWN] = { 0x00, 0x01, 0x02, 0x07, 0x40, 0x7F,
                                                   0x80, 0x81, 0xBF, 0xC0, 0xFE, 0xFF };

static volatile unsigned int *mem;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *programs[OUT_COUNT];

static unsigned int pixel_color(int i) {
    return values[i] | (values[(i + 3) % PIXELS_DRAWN] << 8) | (values[(i + 6) % PIXELS_DRAWN] << 16) |
        (values[(i + 9) % PIXELS_DRAWN] << 24);
}

// The four bytes from offset as a little endian word, read with byte loads
static unsigned int word_from_bytes(unsigned int offset, unsigned int count) {
    const volatile unsigned char *bytes = (const volatile unsigned char *)mem;
    unsigned int word = 0;
    for (unsigned int b = 0; b < count; b++)
        word |= (unsigned int)bytes[offset + b] << (8 * b);
    return word;
}

static void run_case(const struct format_case *fc) {
    for (unsigned int i = 0; i < BLOCK_SIZE / 4; i++)
        mem[i] = FILL_WORD;
    const int wide = fc->output == OUT_HALF4 || fc->output == OUT_FLOAT2;
    SceGxmColorSurface surface;
    const int init = sceGxmColorSurfaceInit(&surface, fc->format, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                            wide ? SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT : SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                            WIDTH, HEIGHT, WIDTH, (void *)mem);
    PRINTF(init, "%s with %s: init", fc->name, output_names[fc->output]);
    if (init < 0)
        return;
    const int begin = render_begin_surface(target, NULL, &surface, NULL, WIDTH, HEIGHT);
    if (begin >= 0) {
        for (int i = 0; i < PIXELS_DRAWN; i++)
            render_rect(programs[fc->output], i, 0, i + 1, 1, 0.5f, pixel_color(i));
    }
    const int result = render_end_surface();
    PRINTF(begin < 0 ? begin : result, "%s with %s: render", fc->name, output_names[fc->output]);
    if (begin < 0 || result < 0)
        return;
    for (int i = 0; i < PIXELS_DRAWN; i++) {
        const unsigned int offset = i * fc->bytes;
        if (fc->bytes <= 4) {
            PRINTF(word_from_bytes(offset, fc->bytes), "%s: pixel %d color %08X", fc->name, i, pixel_color(i));
        } else {
            PRINTF(word_from_bytes(offset, 4), "%s: pixel %d color %08X low word", fc->name, i, pixel_color(i));
            PRINTF(word_from_bytes(offset + 4, 4), "%s: pixel %d color %08X high word", fc->name, i, pixel_color(i));
        }
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the surface memory", error);
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    if (mem == NULL || created < 0)
        test_exit();
    for (int o = 0; o < OUT_COUNT; o++) {
        programs[o] = render_color_program_output(NULL, outputs[o], &error);
        PRINTF(error, "make the %s color program", output_names[o]);
        if (programs[o] == NULL)
            test_exit();
    }
    for (int f = 0; f < FORMAT_COUNT; f++)
        run_case(&formats[f]);
    test_exit();
    return 0;
}
