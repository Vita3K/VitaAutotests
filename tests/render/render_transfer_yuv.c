// How sceGxmTransferCopy converts between the four orders of YUV 4:2:2 pixels, and what sceGxmTransferFill writes in
// each of them.
//
// Two pixels take four bytes, with a Y for each and a U and a V for both. The copies have 4 by 1 pixels from linear to
// linear memory, and every source byte has its own value. A line has the 8 destination bytes in the order of their
// addresses.
// The fills write 4 by 2 pixels at (2, 1) of an image with rows of 16 pixels. A line has the first 8 bytes of the
// rectangle, and how many bytes changed.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define BLOCK_SIZE (64 * 1024)
#define WIDTH 4
#define BYTES (WIDTH * 2)
#define FILL_BYTE 0x5A
#define FILL_STRIDE 32
#define FILL_START (FILL_STRIDE + 2 * 2)
#define FILL_CHECKED 256

static const struct {
    const char *name;
    SceGxmTransferFormat format;
} formats[] = {
    { "VYUY422", SCE_GXM_TRANSFER_FORMAT_VYUY422 },
    { "YVYU422", SCE_GXM_TRANSFER_FORMAT_YVYU422 },
    { "UYVY422", SCE_GXM_TRANSFER_FORMAT_UYVY422 },
    { "YUYV422", SCE_GXM_TRANSFER_FORMAT_YUYV422 },
};

#define FORMAT_COUNT (sizeof(formats) / sizeof(formats[0]))

static volatile unsigned char *src, *dst;

// Prints the name, the results if one is an error, 8 bytes, and what comes after them
static void print_line(const char *name, int result, int finish, const volatile unsigned char *bytes, const char *end) {
    char line[160];
    int length = sceClibSnprintf(line, sizeof(line), "%s:", name);
    if (result < 0 || finish < 0)
        length += sceClibSnprintf(line + length, sizeof(line) - length, " error 0x%08X, finish 0x%08X", result, finish);
    for (int i = 0; i < BYTES; i++)
        length += sceClibSnprintf(line + length, sizeof(line) - length, " %02X", bytes[i]);
    length += sceClibSnprintf(line + length, sizeof(line) - length, "%s\n", end);
    test_output(line, length);
}

static void copy(unsigned int from, unsigned int to) {
    for (int i = 0; i < BYTES; i++)
        src[i] = (unsigned char)(0x11 * (i + 1));
    for (int i = 0; i < BYTES; i++)
        dst[i] = FILL_BYTE;
    const int result = sceGxmTransferCopy(WIDTH, 1, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE, formats[from].format,
                                          SCE_GXM_TRANSFER_LINEAR, (const void *)src, 0, 0, BYTES, formats[to].format,
                                          SCE_GXM_TRANSFER_LINEAR, (void *)dst, 0, 0, BYTES, NULL, 0, NULL);
    const int finish = sceGxmTransferFinish();
    char name[32];
    sceClibSnprintf(name, sizeof(name), "%s to %s", formats[from].name, formats[to].name);
    print_line(name, result, finish, dst, "");
}

static void fill(unsigned int format) {
    for (int i = 0; i < FILL_CHECKED; i++)
        dst[i] = FILL_BYTE;
    const int result = sceGxmTransferFill(0x87654321, formats[format].format, (void *)dst, 2, 1, WIDTH, 2, FILL_STRIDE,
                                          NULL, 0, NULL);
    const int finish = sceGxmTransferFinish();
    int changed = 0;
    for (int i = 0; i < FILL_CHECKED; i++)
        changed += dst[i] != FILL_BYTE;
    char name[32], end[32];
    sceClibSnprintf(name, sizeof(name), "fill %s", formats[format].name);
    sceClibSnprintf(end, sizeof(end), ", %d bytes changed", changed);
    print_line(name, result, finish, dst + FILL_START, end);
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

    for (unsigned int from = 0; from < FORMAT_COUNT; from++) {
        for (unsigned int to = 0; to < FORMAT_COUNT; to++)
            copy(from, to);
    }
    for (unsigned int format = 0; format < FORMAT_COUNT; format++)
        fill(format);

    test_exit();
    return 0;
}
