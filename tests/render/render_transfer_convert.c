// How sceGxmTransferCopy converts pixels between RGB formats, and where it reads and writes linear
// images with offsets and negative strides. The source and the destination are linear, each in its
// own 64 KiB USER_RW_UNCACHE block.
//
// The conversion cases copy 8 by 4 pixels from the base of the source block to the base of the
// destination block, each with a stride of 8 pixels. All 4 source rows hold the same 8 values, and
// the destination block holds 0x5A bytes before each copy. The cases, by source and destination
// format:
// - U5U6U5_BGR, U4U4U4U4_ABGR and U1U5U5U5_ABGR to U8U8U8U8_ABGR, with each channel at its lowest
//   and highest value, and a few mixed values
// - U8U8U8U8_ABGR to U5U6U5_BGR, U4U4U4U4_ABGR and U1U5U5U5_ABGR, from gray pixels whose 4 bytes
//   are all one value, picked so that truncation, rounding and scaling give different results (like
//   0x03, 0x04, 0x07, 0x09, 0xF8 and 0xFC), from 0xFFFFFFFF and 0x11223344, and for U1U5U5U5 also
//   0x00FFFFFF
// - U8U8U8U8_ABGR to U8U8U8_BGR, U8U8_GR and U8_R, and those three to U8U8U8U8_ABGR
// - U2U10U10U10_ABGR to U8U8U8U8_ABGR and back
// - U4U4U4U4_ABGR and U1U5U5U5_ABGR to U5U6U5_BGR, with channels at values where widening to 8 bits
//   first and a plain left shift give different results, like 4 bit 0xF and 5 bit 0x1F
// - U2U10U10U10_ABGR to U4U4U4U4_ABGR, with each 2 bit alpha value and each channel at its highest
// For each case: the copy result and the sceGxmTransferFinish() result. A copy that worked also
// prints the destination value of each of the 8 source values in row 0, how many of the 32
// destination pixels equal the row 0 pixel of their column, and how many destination bytes past
// the 8 by 4 pixels changed.
//
// The layout cases copy U8U8U8U8_ABGR to U8U8U8U8_ABGR. Each source word holds 0xFF5A0000 plus its
// word index in the block, and each destination word holds 0x5A5A5A5A before each copy. Both strides
// are 16 pixels, or -16 when the case says negative. A start address is word 0x2000 of its block,
// or 3 rows past it for a negative stride, so it points at the last of 4 rows. The model is that
// image pixel (x, y) is read at the source start plus (srcY + y) times the source stride plus srcX
// plus x, and written at the same place from the destination start. The cases:
// - 8x4 with no offsets
// - 4x2 from source (3, 2), 4x2 to destination (5, 3), and 4x2 from (3, 2) to (5, 3)
// - 8x4 with a negative source stride, a negative destination stride, and both negative
// - 4x2 from source (2, 1) with a negative source stride, and 4x2 to destination (2, 1) with a
//   negative destination stride
// For each case: the copy result and the sceGxmTransferFinish() result. A copy that worked also
// prints how many destination words changed and how many pixels are where the model puts them.
// Then for the image pixels (0, 0), (width - 1, 0) and (0, height - 1) it prints the source offset
// in pixels from the source start that the destination holds where the model puts the pixel, or
// the word itself when it isn't a source word, and the offset in pixels from the destination start
// where the source pixel the model reads for it landed, or 0x7FFFFFFF when it's nowhere.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define BLOCK_SIZE (64 * 1024)
#define BLOCK_WORDS (BLOCK_SIZE / 4)
#define FILL_BYTE 0x5A
#define FILL 0x5A5A5A5Au
#define LINEAR SCE_GXM_TRANSFER_LINEAR
#define U8U8U8U8 SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR
#define U5U6U5 SCE_GXM_TRANSFER_FORMAT_U5U6U5_BGR
#define U4U4U4U4 SCE_GXM_TRANSFER_FORMAT_U4U4U4U4_ABGR
#define U1U5U5U5 SCE_GXM_TRANSFER_FORMAT_U1U5U5U5_ABGR
#define U2U10U10U10 SCE_GXM_TRANSFER_FORMAT_U2U10U10U10_ABGR
#define U8U8U8 SCE_GXM_TRANSFER_FORMAT_U8U8U8_BGR
#define U8U8 SCE_GXM_TRANSFER_FORMAT_U8U8_GR
#define U8 SCE_GXM_TRANSFER_FORMAT_U8_R
#define CONVERT_WIDTH 8
#define CONVERT_HEIGHT 4
// A source word of the layout cases
#define PATTERN(i) (0xFF5A0000u | ((i) & 0xFFFF))
#define PATTERN_TAG 0xFF5A0000u
#define LAYOUT_STRIDE 16
#define START_WORD 0x2000
// The row a start address points at for a negative stride
#define LAST_ROW 3
#define NOWHERE 0x7FFFFFFF

struct convert_case {
    const char *name;
    SceGxmTransferFormat src_format;
    unsigned int src_size; // bytes per pixel
    SceGxmTransferFormat dst_format;
    unsigned int dst_size;
    unsigned int values[CONVERT_WIDTH];
};

static const struct convert_case convert_cases[] = {
    { "U5U6U5 to U8U8U8U8", U5U6U5, 2, U8U8U8U8, 4,
      { 0x8410, 0xFFFF, 0x0001, 0xF800, 0x07E0, 0x001F, 0x0821, 0x0000 } },
    { "U4U4U4U4 to U8U8U8U8", U4U4U4U4, 2, U8U8U8U8, 4,
      { 0x1234, 0xFFFF, 0x0001, 0x0008, 0xF000, 0x8000, 0x7777, 0x0000 } },
    { "U1U5U5U5 to U8U8U8U8", U1U5U5U5, 2, U8U8U8U8, 4,
      { 0x8000, 0x7FFF, 0x0001, 0x0010, 0x7C00, 0x03E0, 0x0421, 0x0000 } },
    { "U8U8U8U8 to U5U6U5", U8U8U8U8, 4, U5U6U5, 2,
      { 0x02020202, 0x03030303, 0x04040404, 0x07070707, 0x7F7F7F7F, 0xFCFCFCFC, 0xFFFFFFFF, 0x11223344 } },
    { "U8U8U8U8 to U4U4U4U4", U8U8U8U8, 4, U4U4U4U4, 2,
      { 0x07070707, 0x08080808, 0x09090909, 0x7F7F7F7F, 0x80808080, 0xF8F8F8F8, 0xFFFFFFFF, 0x11223344 } },
    { "U8U8U8U8 to U1U5U5U5", U8U8U8U8, 4, U1U5U5U5, 2,
      { 0x00000000, 0x04040404, 0x07070707, 0x7F7F7F7F, 0x80808080, 0xFFFFFFFF, 0x00FFFFFF, 0x11223344 } },
    { "U8U8U8U8 to U8U8U8", U8U8U8U8, 4, U8U8U8, 3,
      { 0x11223344, 0xFFEEDDCC, 0x00000000, 0xFF000000, 0x00FFFFFF, 0x80808080, 0x01020304, 0xFFFFFFFF } },
    { "U8U8U8U8 to U8U8", U8U8U8U8, 4, U8U8, 2,
      { 0x11223344, 0xFFEEDDCC, 0x00000000, 0xFF000000, 0x00FFFFFF, 0x80808080, 0x01020304, 0xFFFFFFFF } },
    { "U8U8U8U8 to U8", U8U8U8U8, 4, U8, 1,
      { 0x11223344, 0xFFEEDDCC, 0x00000000, 0xFF000000, 0x00FFFFFF, 0x80808080, 0x01020304, 0xFFFFFFFF } },
    { "U8U8U8 to U8U8U8U8", U8U8U8, 3, U8U8U8U8, 4,
      { 0x000000, 0x223344, 0xEEDDCC, 0xFF0000, 0x00FF00, 0x0000FF, 0x808080, 0xFFFFFF } },
    { "U8U8 to U8U8U8U8", U8U8, 2, U8U8U8U8, 4,
      { 0x0000, 0x3344, 0xDDCC, 0xFF00, 0x00FF, 0x0102, 0x8080, 0xFFFF } },
    { "U8 to U8U8U8U8", U8, 1, U8U8U8U8, 4, { 0x00, 0x01, 0x44, 0x7F, 0x80, 0xCC, 0xFE, 0xFF } },
    { "U2U10U10U10 to U8U8U8U8", U2U10U10U10, 4, U8U8U8U8, 4,
      { 0x00000000, 0xC0000000, 0x40000000, 0x3FF00000, 0x000FFC00, 0x000003FF, 0x20080201, 0xFFFFFFFF } },
    { "U8U8U8U8 to U2U10U10U10", U8U8U8U8, 4, U2U10U10U10, 4,
      { 0x11223344, 0xFF000000, 0x40000000, 0x80000000, 0x00FF0000, 0x0000FF00, 0x000000FF, 0x01010101 } },
    { "U4U4U4U4 to U5U6U5", U4U4U4U4, 2, U5U6U5, 2,
      { 0x000F, 0x00F0, 0x0F00, 0xFFFF, 0x7777, 0x0008, 0x0001, 0x1234 } },
    { "U1U5U5U5 to U5U6U5", U1U5U5U5, 2, U5U6U5, 2,
      { 0x03E0, 0x0200, 0x0020, 0x7FFF, 0x8000, 0x7C00, 0x001F, 0x0000 } },
    { "U2U10U10U10 to U4U4U4U4", U2U10U10U10, 4, U4U4U4U4, 2,
      { 0x00000000, 0x40000000, 0x80000000, 0xC0000000, 0x3FF00000, 0x000FFC00, 0x000003FF, 0xFFFFFFFF } },
};

struct layout_case {
    const char *name;
    unsigned int width, height;
    unsigned int src_x, src_y;
    unsigned int dst_x, dst_y;
    int src_stride, dst_stride; // in pixels
};

static const struct layout_case layout_cases[] = {
    { "8x4", 8, 4, 0, 0, 0, 0, LAYOUT_STRIDE, LAYOUT_STRIDE },
    { "4x2 from source (3, 2)", 4, 2, 3, 2, 0, 0, LAYOUT_STRIDE, LAYOUT_STRIDE },
    { "4x2 to destination (5, 3)", 4, 2, 0, 0, 5, 3, LAYOUT_STRIDE, LAYOUT_STRIDE },
    { "4x2 from source (3, 2) to destination (5, 3)", 4, 2, 3, 2, 5, 3, LAYOUT_STRIDE, LAYOUT_STRIDE },
    { "8x4 with a negative source stride", 8, 4, 0, 0, 0, 0, -LAYOUT_STRIDE, LAYOUT_STRIDE },
    { "8x4 with a negative destination stride", 8, 4, 0, 0, 0, 0, LAYOUT_STRIDE, -LAYOUT_STRIDE },
    { "8x4 with both strides negative", 8, 4, 0, 0, 0, 0, -LAYOUT_STRIDE, -LAYOUT_STRIDE },
    { "4x2 from source (2, 1) with a negative source stride", 4, 2, 2, 1, 0, 0, -LAYOUT_STRIDE, LAYOUT_STRIDE },
    { "4x2 to destination (2, 1) with a negative destination stride", 4, 2, 0, 0, 2, 1, LAYOUT_STRIDE,
      -LAYOUT_STRIDE },
};

static volatile unsigned int *src_words, *dst_words;
static volatile unsigned char *src_bytes, *dst_bytes;

// Writes the low count bytes of value at p, little endian
static void write_pixel(volatile unsigned char *p, unsigned int count, unsigned int value) {
    for (unsigned int i = 0; i < count; i++)
        p[i] = (unsigned char)(value >> (8 * i));
}

// Reads count bytes at p, little endian
static unsigned int read_pixel(const volatile unsigned char *p, unsigned int count) {
    unsigned int value = 0;
    for (unsigned int i = 0; i < count; i++)
        value |= (unsigned int)p[i] << (8 * i);
    return value;
}

static void fill_destination(void) {
    for (unsigned int i = 0; i < BLOCK_WORDS; i++)
        dst_words[i] = FILL;
}

static void run_convert(const struct convert_case *cc) {
    const unsigned int src_stride = CONVERT_WIDTH * cc->src_size;
    const unsigned int dst_stride = CONVERT_WIDTH * cc->dst_size;
    fill_destination();
    for (unsigned int y = 0; y < CONVERT_HEIGHT; y++) {
        for (unsigned int x = 0; x < CONVERT_WIDTH; x++)
            write_pixel(src_bytes + y * src_stride + x * cc->src_size, cc->src_size, cc->values[x]);
    }
    const int result = sceGxmTransferCopy(CONVERT_WIDTH, CONVERT_HEIGHT, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE,
                                          cc->src_format, LINEAR, (const void *)src_bytes, 0, 0, (int)src_stride,
                                          cc->dst_format, LINEAR, (void *)dst_bytes, 0, 0, (int)dst_stride, NULL, 0,
                                          NULL);
    PRINTF(result, "%s: copy", cc->name);
    PRINTF(sceGxmTransferFinish(), "%s: finish", cc->name);
    if (result < 0)
        return;

    for (unsigned int x = 0; x < CONVERT_WIDTH; x++)
        PRINTF(read_pixel(dst_bytes + x * cc->dst_size, cc->dst_size), "%s: 0x%08X becomes", cc->name,
               cc->values[x]);
    int same = 0;
    for (unsigned int y = 0; y < CONVERT_HEIGHT; y++) {
        for (unsigned int x = 0; x < CONVERT_WIDTH; x++) {
            same += read_pixel(dst_bytes + y * dst_stride + x * cc->dst_size, cc->dst_size) ==
                    read_pixel(dst_bytes + x * cc->dst_size, cc->dst_size);
        }
    }
    PRINTF(same, "%s: pixels equal to row 0 in their column", cc->name);
    int outside = 0;
    for (unsigned int i = CONVERT_HEIGHT * dst_stride; i < BLOCK_SIZE; i++)
        outside += dst_bytes[i] != FILL_BYTE;
    PRINTF(outside, "%s: bytes changed past the copy", cc->name);
}

// The word index of image pixel (x, y) by the model, from start with the offset and stride
static int model_index(int start, unsigned int offset_x, unsigned int offset_y, int stride, unsigned int x,
                       unsigned int y) {
    return start + (int)(offset_y + y) * stride + (int)(offset_x + x);
}

static void probe(const struct layout_case *lc, int src_start, int dst_start, unsigned int x, unsigned int y) {
    const int src_index = model_index(src_start, lc->src_x, lc->src_y, lc->src_stride, x, y);
    const int dst_index = model_index(dst_start, lc->dst_x, lc->dst_y, lc->dst_stride, x, y);
    const unsigned int word = dst_words[dst_index];
    const int held = (word & 0xFFFF0000u) == PATTERN_TAG ? (int)(word & 0xFFFF) - src_start : (int)word;
    PRINTF(held, "%s: image (%u, %u) at the model place holds source offset", lc->name, x, y);
    int landed = NOWHERE;
    for (int i = 0; i < BLOCK_WORDS && landed == NOWHERE; i++) {
        if (dst_words[i] == PATTERN(src_index))
            landed = i - dst_start;
    }
    PRINTF(landed, "%s: source pixel of image (%u, %u) landed at destination offset", lc->name, x, y);
}

static void run_layout(const struct layout_case *lc) {
    const int src_start = START_WORD + (lc->src_stride < 0 ? LAST_ROW * LAYOUT_STRIDE : 0);
    const int dst_start = START_WORD + (lc->dst_stride < 0 ? LAST_ROW * LAYOUT_STRIDE : 0);
    fill_destination();
    const int result = sceGxmTransferCopy(lc->width, lc->height, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE, U8U8U8U8,
                                          LINEAR, (const void *)(src_words + src_start), lc->src_x, lc->src_y,
                                          lc->src_stride * 4, U8U8U8U8, LINEAR, (void *)(dst_words + dst_start),
                                          lc->dst_x, lc->dst_y, lc->dst_stride * 4, NULL, 0, NULL);
    PRINTF(result, "%s: copy", lc->name);
    PRINTF(sceGxmTransferFinish(), "%s: finish", lc->name);
    if (result < 0)
        return;

    int changed = 0;
    for (unsigned int i = 0; i < BLOCK_WORDS; i++)
        changed += dst_words[i] != FILL;
    PRINTF(changed, "%s: destination words changed", lc->name);
    int matches = 0;
    for (unsigned int y = 0; y < lc->height; y++) {
        for (unsigned int x = 0; x < lc->width; x++) {
            const int src_index = model_index(src_start, lc->src_x, lc->src_y, lc->src_stride, x, y);
            const int dst_index = model_index(dst_start, lc->dst_x, lc->dst_y, lc->dst_stride, x, y);
            matches += dst_words[dst_index] == PATTERN(src_index);
        }
    }
    PRINTF(matches, "%s: pixels where the model puts them", lc->name);
    probe(lc, src_start, dst_start, 0, 0);
    probe(lc, src_start, dst_start, lc->width - 1, 0);
    probe(lc, src_start, dst_start, 0, lc->height - 1);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    src_words = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("make the source memory", error);
    dst_words = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("make the destination memory", error);
    if (src_words == NULL || dst_words == NULL)
        test_exit();
    src_bytes = (volatile unsigned char *)src_words;
    dst_bytes = (volatile unsigned char *)dst_words;

    for (unsigned int i = 0; i < BLOCK_WORDS; i++)
        src_words[i] = 0;
    for (unsigned int c = 0; c < sizeof(convert_cases) / sizeof(convert_cases[0]); c++)
        run_convert(&convert_cases[c]);

    for (unsigned int i = 0; i < BLOCK_WORDS; i++)
        src_words[i] = PATTERN(i);
    for (unsigned int c = 0; c < sizeof(layout_cases) / sizeof(layout_cases[0]); c++)
        run_layout(&layout_cases[c]);

    test_exit();
    return 0;
}
