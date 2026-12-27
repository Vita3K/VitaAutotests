// Fills a part of a surface with sceGxmTransferFill, with a value that isn't 0, in color formats with 1 to 4 bytes for
// each pixel, and checks that a later scene on the surface keeps it.
//
// The surface is linear, 32x32 pixels, in USER_RW_UNCACHE memory. A scene draws all of it in one color. After
// sceGxmFinish a transfer fills the 16x8 pixels from (8, 4), in a transfer format with the same number of bytes. The
// value is one that a scene stores as it loaded it. Then a second scene draws only the last pixel, in another color.
// The CPU doesn't read the memory before that. For each format it prints the results of the calls, how many of the
// filled pixels have the value, how many of the others, without the last one, have the color of the first pixel, and
// whether both scenes drew their own color.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "test.h"

#define SIZE 32
#define LEFT 8
#define TOP 4
#define FILL_WIDTH 16
#define FILL_HEIGHT 8
#define BLOCK_SIZE (64 * 1024)
#define COLOR 0xFF4080C0u
#define LAST_COLOR 0xFFFFFFFFu
#define BYTE_BEFORE 0x5A

enum { OUT_UCHAR4, OUT_CHAR4, OUT_HALF4, OUT_HALF2, OUT_FLOAT, OUT_COUNT };

static const SceGxmOutputRegisterFormat outputs[OUT_COUNT] = {
    SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_OUTPUT_REGISTER_FORMAT_CHAR4, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4,
    SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF2,  SCE_GXM_OUTPUT_REGISTER_FORMAT_FLOAT,
};

#define FORMAT(f, bytes, output, value) { #f, SCE_GXM_COLOR_FORMAT_##f, bytes, output, value }

static const struct {
    const char *name;
    SceGxmColorFormat format;
    unsigned int bytes;
    int output;
    unsigned int value;
} formats[] = {
    FORMAT(U8_R, 1, OUT_UCHAR4, 0xA5A5A5A5),
    FORMAT(U8U8_GR, 2, OUT_UCHAR4, 0x8CA6),
    FORMAT(U8U8U8_BGR, 3, OUT_UCHAR4, 0xA5A5A5A5),
    FORMAT(U4U4U4U4_ABGR, 2, OUT_UCHAR4, 0x8CA6),
    FORMAT(U5U6U5_BGR, 2, OUT_UCHAR4, 0x8CA6),
    FORMAT(U1U5U5U5_ABGR, 2, OUT_UCHAR4, 0x8CA6),
    FORMAT(U8U3U3U2_ARGB, 2, OUT_UCHAR4, 0x8CA6),
    FORMAT(U8U8U8U8_ABGR, 4, OUT_UCHAR4, 0x8CA61734),
    FORMAT(S8S8S8S8_ABGR, 4, OUT_CHAR4, 0x7F261734),
    FORMAT(U2U10U10U10_ABGR, 4, OUT_HALF4, 0xFFF003FF),
    FORMAT(F16_R, 2, OUT_HALF2, 0x3A40),
    FORMAT(F16F16_GR, 4, OUT_HALF2, 0x3A403C40),
    FORMAT(F32_R, 4, OUT_FLOAT, 0x3F480000),
    // Red 1, green 0.625 and blue 0.75, alpha 2/3
    FORMAT(U2F10F10F10_ABGR, 4, OUT_HALF4, 0x80000000 | 0x1D0 << 20 | 0x1C8 << 10 | 0x1E0),
    FORMAT(F10F11F11_BGR, 4, OUT_HALF4, 0x1D0u << 22 | 0x390 << 11 | 0x3C0),
    // Three mantissas with their highest bit
    FORMAT(SE5M9M9M9_BGR, 4, OUT_HALF4, 0x80000000 | 0x140 << 18 | 0x180 << 9 | 0x120),
};
#define FORMATS ((int)(sizeof(formats) / sizeof(formats[0])))

static const SceGxmTransferFormat transfer_formats[] = {
    SCE_GXM_TRANSFER_FORMAT_U8_R,
    SCE_GXM_TRANSFER_FORMAT_U8U8_GR,
    SCE_GXM_TRANSFER_FORMAT_U8U8U8_BGR,
    SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR,
};

static SceGxmRenderTarget *target;
static volatile unsigned char *memory;

static unsigned int read_pixel(unsigned int x, unsigned int y, unsigned int bytes) {
    unsigned int pixel = 0;
    for (unsigned int i = 0; i < bytes; i++)
        pixel |= (unsigned int)memory[(y * SIZE + x) * bytes + i] << (8 * i);
    return pixel;
}

static int draw(const SceGxmColorSurface *surface, SceGxmFragmentProgram *program, int start, unsigned int color) {
    const int begin = render_begin_surface(target, NULL, surface, NULL, SIZE, SIZE);
    if (begin >= 0)
        render_rect(program, start, start, SIZE, SIZE, 0.5f, color);
    const int end = render_end_surface();
    return begin < 0 ? begin : end;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the surface memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    if (memory == NULL || created < 0)
        test_exit();
    SceGxmFragmentProgram *programs[OUT_COUNT];
    for (int i = 0; i < OUT_COUNT; i++) {
        programs[i] = render_color_program_output(NULL, outputs[i], &error);
        if (programs[i] == NULL) {
            PRINTF(error, "make program %d", i);
            test_exit();
        }
    }

    for (int f = 0; f < FORMATS; f++) {
        const char *name = formats[f].name;
        const unsigned int bytes = formats[f].bytes;
        const unsigned int value = bytes == 4 ? formats[f].value : formats[f].value & ((1u << (8 * bytes)) - 1);
        memset((void *)memory, BYTE_BEFORE, SIZE * SIZE * 4);
        SceGxmColorSurface surface;
        const int init = sceGxmColorSurfaceInit(
            &surface, formats[f].format, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
            formats[f].output == OUT_HALF4 ? SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT : SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
            SIZE, SIZE, SIZE, (void *)memory);
        PRINTF(init, "%s: init", name);
        if (init < 0)
            continue;
        SceGxmFragmentProgram *program = programs[formats[f].output];
        PRINTF(draw(&surface, program, 0, COLOR), "%s: draw all of it", name);
        PRINTF(sceGxmTransferFill(formats[f].value, transfer_formats[bytes - 1], (void *)memory, LEFT, TOP, FILL_WIDTH,
                                  FILL_HEIGHT, SIZE * bytes, NULL, 0, NULL),
               "%s: fill", name);
        sceGxmTransferFinish();
        PRINTF(draw(&surface, program, SIZE - 1, LAST_COLOR), "%s: draw the last pixel", name);

        const unsigned int before = (BYTE_BEFORE * 0x01010101u) >> (32 - 8 * bytes);
        const unsigned int first = read_pixel(0, 0, bytes);
        const unsigned int last = read_pixel(SIZE - 1, SIZE - 1, bytes);
        unsigned int filled = 0, others = 0;
        for (unsigned int y = 0; y < SIZE; y++) {
            for (unsigned int x = 0; x < SIZE; x++) {
                const unsigned int pixel = read_pixel(x, y, bytes);
                if (x - LEFT < FILL_WIDTH && y - TOP < FILL_HEIGHT)
                    filled += pixel == value;
                else if (x != SIZE - 1 || y != SIZE - 1)
                    others += pixel == first;
            }
        }
        PRINTF(filled, "%s: pixels with the value", name);
        PRINTF(others, "%s: other pixels with the color", name);
        PRINTF(first != value && first != before, "%s: the first scene drew another value", name);
        PRINTF(last != first && last != value && last != before, "%s: the second scene drew the last pixel", name);
    }
    test_exit();
    return 0;
}
