// Which pixels the color key of sceGxmTransferCopy leaves out, in each format that takes one.
//
// The source and the destination are linear, 8 by 1 pixels. The fourth and the fifth source pixel only differ in the
// lowest bit of each byte, so many formats can't tell them apart. The key is the fourth pixel, once as it is in memory
// and once with 8 bits for each component, as a copy to U8U8U8U8_ABGR writes it. The one that matches is used in both
// modes, with a mask of all bits, those of green, or all without those of alpha, so also with bits outside of the mask.
// A line has the key, the mask, the mode, and a letter for each pixel: c when it was copied, - when the destination
// kept its old value, and x for another value.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define BLOCK_SIZE (64 * 1024)
#define WIDTH 8
#define KEY_PIXEL 3
#define FILL_BYTE 0x5A
#define PASS SCE_GXM_TRANSFER_COLORKEY_PASS
#define REJECT SCE_GXM_TRANSFER_COLORKEY_REJECT

struct format {
    const char *name;
    SceGxmTransferFormat format;
    unsigned int bytes;
};

#define FORMAT(name, bytes) { #name, SCE_GXM_TRANSFER_FORMAT_##name, bytes }

enum { U8, U4U4U4U4, U1U5U5U5, U5U6U5, U8U8, U8U8U8, U8U8U8U8, U2U10U10U10, FORMAT_COUNT };

static const struct format formats[FORMAT_COUNT] = {
    FORMAT(U8_R, 1),    FORMAT(U4U4U4U4_ABGR, 2), FORMAT(U1U5U5U5_ABGR, 2), FORMAT(U5U6U5_BGR, 2),
    FORMAT(U8U8_GR, 2), FORMAT(U8U8U8_BGR, 3),    FORMAT(U8U8U8U8_ABGR, 4), FORMAT(U2U10U10U10_ABGR, 4),
};

// With 8 bits for each component the first pixel has the green of the fourth, and the seventh all but its alpha
static const unsigned int pixels[WIDTH] = {
    0x0000BB00, 0x11223344, 0x55667788, 0x99AABBCC, 0x98ABBACD, 0xDDEEFF10, 0x00AABBCC, 0xFFFFFFFF,
};

static volatile unsigned char *src, *dst;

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

static int copy(const struct format *from, const struct format *to, unsigned int key, unsigned int mask,
                SceGxmTransferColorKeyMode mode) {
    for (unsigned int i = 0; i < WIDTH; i++)
        write_pixel(src + i * from->bytes, from->bytes, pixels[i]);
    for (unsigned int i = 0; i < WIDTH * 4; i++)
        dst[i] = FILL_BYTE;
    const int result =
        sceGxmTransferCopy(WIDTH, 1, key, mask, mode, from->format, SCE_GXM_TRANSFER_LINEAR, (const void *)src, 0, 0,
                           (int)(WIDTH * from->bytes), to->format, SCE_GXM_TRANSFER_LINEAR, (void *)dst, 0, 0,
                           (int)(WIDTH * to->bytes), NULL, 0, NULL);
    const int finish = sceGxmTransferFinish();
    return result < 0 ? result : finish;
}

static void copy_with_key(const struct format *from, const struct format *to, unsigned int key, unsigned int mask,
                          SceGxmTransferColorKeyMode mode) {
    // What a copy without a key writes
    unsigned int copied[WIDTH];
    int result = copy(from, to, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE);
    for (unsigned int i = 0; i < WIDTH; i++)
        copied[i] = read_pixel(dst + i * to->bytes, to->bytes);
    if (result >= 0)
        result = copy(from, to, key, mask, mode);

    char line[160];
    int length = sceClibSnprintf(line, sizeof(line), "%s to %s, key 0x%08X, mask 0x%08X, %s: ", from->name, to->name,
                                 key, mask, mode == PASS ? "pass" : "reject");
    if (result < 0)
        length += sceClibSnprintf(line + length, sizeof(line) - length, "error 0x%08X", result);
    for (unsigned int i = 0; i < WIDTH && result >= 0; i++) {
        const unsigned int pixel = read_pixel(dst + i * to->bytes, to->bytes);
        const unsigned int old = 0x5A5A5A5Au >> (32 - to->bytes * 8);
        line[length++] = pixel == copied[i] ? 'c' : pixel == old ? '-' : 'x';
    }
    line[length++] = '\n';
    line[length] = '\0';
    test_output(line, length);
}

// The fourth pixel with 8 bits for each component, as a copy writes it
static unsigned int get_wide_key(const struct format *from) {
    copy(from, &formats[U8U8U8U8], 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE);
    return read_pixel(dst + KEY_PIXEL * 4, 4);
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

    for (int i = 0; i < FORMAT_COUNT; i++) {
        const struct format *format = &formats[i];
        const unsigned int raw = pixels[KEY_PIXEL] & (0xFFFFFFFFu >> (32 - format->bytes * 8));
        const unsigned int wide = get_wide_key(format);
        copy_with_key(format, format, raw, 0xFFFFFFFF, REJECT);
        if (wide != raw)
            copy_with_key(format, format, wide, 0xFFFFFFFF, REJECT);
        const unsigned int key = i == U2U10U10U10 ? raw : wide;
        copy_with_key(format, format, key, 0xFFFFFFFF, PASS);
        copy_with_key(format, format, key, 0x0000FF00, REJECT);
        copy_with_key(format, format, key, 0x00FFFFFF, REJECT);
    }
    // Between two formats, where the destination has fewer or more bits than the source
    copy_with_key(&formats[U8U8U8U8], &formats[U5U6U5], pixels[KEY_PIXEL], 0xFFFFFFFF, REJECT);
    copy_with_key(&formats[U8U8U8U8], &formats[U5U6U5], pixels[KEY_PIXEL], 0x00FFFFFF, PASS);
    copy_with_key(&formats[U5U6U5], &formats[U8U8U8U8], get_wide_key(&formats[U5U6U5]), 0xFFFFFFFF, REJECT);
    copy_with_key(&formats[U5U6U5], &formats[U8U8U8U8], get_wide_key(&formats[U5U6U5]), 0x00FFFFFF, PASS);
    copy_with_key(&formats[U4U4U4U4], &formats[U5U6U5], get_wide_key(&formats[U4U4U4U4]), 0xFFFFFFFF, REJECT);

    test_exit();
    return 0;
}
