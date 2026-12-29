// What sceGxmTransferDownscale makes of 2 by 2 pixels, in each format it takes and from one format to another.
//
// The source is linear, 16 by 2 pixels, so the destination gets 8 by 1. Each block of 2 by 2 pixels has another set of
// four values, and the components of a pixel take their values from different sets. Some sets give another average when
// the columns are added before the rows, when the sum of all four is divided at once, or when it's rounded up. Between
// formats with a different number of bits some give another one when the conversion comes before the average.
// A line has the 8 destination pixels, read as little endian numbers.
//
// The last cases downscale 16 by 4 pixels of U8U8U8U8_ABGR with offsets and negative strides, and print how many of the
// 8 by 2 pixels are where they should be, and how many other words of the destination changed.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

#include "render.h"
#include "test.h"

#define BLOCK_SIZE (64 * 1024)
#define WIDTH 16
#define BLOCKS (WIDTH / 2)
#define FILL_BYTE 0x5A
// No average of the last cases has this value
#define FILL_WORD 0xA5A5A5A5u
// Instead of a value: the highest one of a component, and the one with only its highest bit
#define HIGHEST 0x1000
#define MIDDLE 0x2000

struct format {
    const char *name;
    SceGxmTransferFormat format;
    unsigned int bytes;
    // How many bits the components have, from the lowest bit on
    unsigned char bits[4];
};

#define FORMAT(name, bytes, ...) { #name, SCE_GXM_TRANSFER_FORMAT_##name, bytes, { __VA_ARGS__ } }

enum { U8, U4U4U4U4, U1U5U5U5, U5U6U5, U8U8, U8U8U8, U8U8U8U8, U2U10U10U10, FORMAT_COUNT };

static const struct format formats[FORMAT_COUNT] = {
    FORMAT(U8_R, 1, 8),
    FORMAT(U4U4U4U4_ABGR, 2, 4, 4, 4, 4),
    FORMAT(U1U5U5U5_ABGR, 2, 5, 5, 5, 1),
    FORMAT(U5U6U5_BGR, 2, 5, 6, 5),
    FORMAT(U8U8_GR, 2, 8, 8),
    FORMAT(U8U8U8_BGR, 3, 8, 8, 8),
    FORMAT(U8U8U8U8_ABGR, 4, 8, 8, 8, 8),
    FORMAT(U2U10U10U10_ABGR, 4, 10, 10, 10, 2),
};

// The four values of a component in a block, the upper row first
static const int sets[BLOCKS][4] = {
    { 0, 0, 0, 1 },
    { 1, 0, 1, 0 },
    { 1, 1, 0, 1 },
    { 1, 0, 1, 2 },
    { 0, 1, 1, 2 },
    { HIGHEST, HIGHEST - 1, HIGHEST, HIGHEST - 1 },
    { HIGHEST, HIGHEST, HIGHEST - 1, HIGHEST },
    { MIDDLE - 1, MIDDLE, MIDDLE + 1, MIDDLE },
};

// The ones for components that lose bits, whose average is a value that keeps its highest bits
static const int lossy_sets[BLOCKS][4] = {
    { 7, 9, 7, 9 },         { 15, 17, 17, 15 },     { 3, 5, 5, 3 }, { 127, 129, 129, 127 },
    { 63, 65, 63, 65 },     { 255, 254, 254, 255 }, { 1, 0, 1, 2 }, { 0x21, 0x43, 0x65, 0x87 },
};

static volatile unsigned char *src, *dst;
static int other_bytes;

static unsigned int get_value(int value, unsigned int bits) {
    if (value >= MIDDLE - 1)
        value += (1 << (bits - 1)) - MIDDLE;
    else if (value >= HIGHEST - 1)
        value += (1 << bits) - 1 - HIGHEST;
    return value & ((1u << bits) - 1);
}

static void write_pixel(volatile unsigned char *p, unsigned int bytes, unsigned int value) {
    for (unsigned int i = 0; i < bytes; i++)
        p[i] = (unsigned char)(value >> (8 * i));
}

static unsigned int read_pixel(const volatile unsigned char *p, unsigned int bytes) {
    unsigned int value = 0;
    for (unsigned int i = 0; i < bytes; i++)
        value |= (unsigned int)p[i] << (8 * i);
    return value;
}

static void downscale(const struct format *from, const struct format *to, const int values[BLOCKS][4]) {
    for (unsigned int i = 0; i < WIDTH * 2; i++) {
        const unsigned int block = i % WIDTH / 2;
        unsigned int pixel = 0, shift = 0;
        for (unsigned int c = 0; c < 4 && from->bits[c] != 0; c++) {
            const int value = values[(block + c) % BLOCKS][i / WIDTH * 2 + i % 2];
            pixel |= get_value(value, from->bits[c]) << shift;
            shift += from->bits[c];
        }
        write_pixel(src + i * from->bytes, from->bytes, pixel);
    }
    for (unsigned int i = 0; i < WIDTH * 4 * 2; i++)
        dst[i] = FILL_BYTE;

    const int result =
        sceGxmTransferDownscale(from->format, (const void *)src, 0, 0, WIDTH, 2, (int)(WIDTH * from->bytes), to->format,
                                (void *)dst, 0, 0, (int)(BLOCKS * to->bytes), NULL, 0, NULL);
    const int finish = sceGxmTransferFinish();

    char line[256];
    int length = sceClibSnprintf(line, sizeof(line), "%s to %s:", from->name, to->name);
    if (result < 0 || finish < 0)
        length += sceClibSnprintf(line + length, sizeof(line) - length, " error 0x%08X, finish 0x%08X", result, finish);
    for (unsigned int i = 0; i < BLOCKS; i++)
        length += sceClibSnprintf(line + length, sizeof(line) - length, " %0*X", (int)(to->bytes * 2),
                                  read_pixel(dst + i * to->bytes, to->bytes));
    length += sceClibSnprintf(line + length, sizeof(line) - length, "\n");
    test_output(line, length);
    for (unsigned int i = BLOCKS * to->bytes; i < WIDTH * 4 * 2; i++)
        other_bytes += dst[i] != FILL_BYTE;
}

// Downscales 16 by 4 pixels from the middle of one block to the middle of the other. The strides are in pixels, with a
// negative one the rows go backwards from there.
static void downscale_part(const char *name, unsigned int src_x, unsigned int src_y, int src_stride, unsigned int dst_x,
                           unsigned int dst_y, int dst_stride) {
    volatile unsigned int *const from = (volatile unsigned int *)src + BLOCK_SIZE / 8;
    volatile unsigned int *const to = (volatile unsigned int *)dst + BLOCK_SIZE / 8;
    // All four components of a pixel are 4 times its number, so the average of a block has no rounding
    for (int i = -BLOCK_SIZE / 8; i < BLOCK_SIZE / 8; i++) {
        from[i] = 0;
        to[i] = FILL_WORD;
    }
    for (int i = 0; i < WIDTH * 4; i++)
        from[((int)src_y + i / WIDTH) * src_stride + (int)src_x + i % WIDTH] = i * 0x04040404u;
    const int result = sceGxmTransferDownscale(SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR, (const void *)from, src_x, src_y,
                                               WIDTH, 4, src_stride * 4, SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR,
                                               (void *)to, dst_x, dst_y, dst_stride * 4, NULL, 0, NULL);
    const int finish = sceGxmTransferFinish();

    int right = 0, changed = 0;
    for (int i = -BLOCK_SIZE / 8; i < BLOCK_SIZE / 8; i++)
        changed += to[i] != FILL_WORD;
    for (int i = 0; i < BLOCKS * 2; i++) {
        // The average of a pixel, the next one and the two below them
        const unsigned int value = (i / BLOCKS * 2 * WIDTH + i % BLOCKS * 2) * 4 + 2 + WIDTH * 2;
        right += to[((int)dst_y + i / BLOCKS) * dst_stride + (int)dst_x + i % BLOCKS] == value * 0x01010101u;
    }
    char line[160];
    const int length = sceClibSnprintf(line, sizeof(line), "%s: 0x%08X, finish 0x%08X, %d pixels right, %d other\n",
                                       name, result, finish, right, changed - right);
    test_output(line, length);
}

int main(void) {
    int error = render_init();
    if (error < 0) {
        PRINT("set up rendering", error);
        test_exit();
    }
    src = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    if (src != NULL)
        dst = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    if (src == NULL || dst == NULL) {
        PRINT("allocate the images", error);
        test_exit();
    }

    for (int i = 0; i < FORMAT_COUNT; i++)
        downscale(&formats[i], &formats[i], sets);
    for (int i = 0; i < FORMAT_COUNT; i++) {
        if (i != U8U8U8U8)
            downscale(&formats[U8U8U8U8], &formats[i], lossy_sets);
    }
    for (int i = 0; i < FORMAT_COUNT; i++) {
        if (i != U8U8U8U8)
            downscale(&formats[i], &formats[U8U8U8U8], i == U2U10U10U10 ? lossy_sets : sets);
    }
    downscale(&formats[U4U4U4U4], &formats[U5U6U5], sets);
    downscale(&formats[U5U6U5], &formats[U4U4U4U4], sets);
    downscale(&formats[U2U10U10U10], &formats[U5U6U5], lossy_sets);
    PRINT("bytes changed after the pixels", other_bytes);

    downscale_part("from (3, 2)", 3, 2, 32, 0, 0, 16);
    downscale_part("to (5, 3)", 0, 0, 16, 5, 3, 16);
    downscale_part("from (3, 2) to (5, 3)", 3, 2, 32, 5, 3, 24);
    downscale_part("with a negative source stride", 0, 0, -32, 0, 0, 16);
    downscale_part("with a negative destination stride", 0, 0, 32, 0, 0, -16);
    downscale_part("from (1, 2) to (2, 1) with negative strides", 1, 2, -32, 2, 1, -16);

    test_exit();
    return 0;
}
