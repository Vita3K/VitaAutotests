// Where sceGxmTransferCopy puts pixels in tiled and swizzled images, U8U8U8U8_ABGR, and which offsets
// and strides it takes for them. A linear source pixel holds its memory index in its low 16 bits,
// 0x5A in the third byte and 0xFF in the top one, and the destination holds 0x5A5A5A5A before each
// copy. Tiled and swizzled sources hold the same pattern by memory index. The cases:
// - linear to tiled, 64x64 with a stride of 64 or 128 pixels, 64x64 at (32, 32) with a stride of
//   128, 32x32 at (32, 32) and 8x8 at (4, 4) with a stride of 64, and 40x40 with a stride of 40,
//   which isn't a multiple of 32, or 64
// - linear to tiled 32x64 with a stride of 40 or 72
// - linear to swizzled, 64x64, 64x32, 16x16 at (16, 16) with a stride of 64 or 16 pixels, and 16x16
//   with a stride of 64
// - tiled to linear 64x64, 32x64 with a stride of 40 or 72, and swizzled to linear 64x32
// For each case: the copy result and the sceGxmTransferFinish() result. A case the copy takes also prints how many destination words
// changed, how many pixels match each model, and where a few source pixels landed. A case it refuses
// only shows the error, so the placement of offsets, other strides and smaller rectangles in tiled
// and swizzled images is not measured here.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define BLOCK_SIZE (256 * 1024)
#define BLOCK_WORDS (BLOCK_SIZE / 4)
#define FILL 0x5A5A5A5Au
#define PATTERN(i) (0xFF5A0000u | ((i) & 0xFFFF))
#define FORMAT SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR
#define LINEAR SCE_GXM_TRANSFER_LINEAR
#define TILED SCE_GXM_TRANSFER_TILED
#define SWIZZLED SCE_GXM_TRANSFER_SWIZZLED

struct transfer_case {
    const char *name;
    SceGxmTransferType src_type;
    SceGxmTransferType dst_type;
    unsigned int width, height;
    unsigned int src_stride, dst_stride; // in pixels
    unsigned int dst_x, dst_y;
};

static const struct transfer_case cases[] = {
    { "linear to tiled 64x64", LINEAR, TILED, 64, 64, 64, 64, 0, 0 },
    { "linear to tiled 64x64 at (32, 32), stride 128", LINEAR, TILED, 64, 64, 64, 128, 32, 32 },
    { "linear to tiled 64x64, stride 128", LINEAR, TILED, 64, 64, 64, 128, 0, 0 },
    { "linear to tiled 32x32 at (32, 32), stride 64", LINEAR, TILED, 32, 32, 32, 64, 32, 32 },
    { "linear to tiled 8x8 at (4, 4), stride 64", LINEAR, TILED, 8, 8, 8, 64, 4, 4 },
    { "linear to tiled 40x40, stride 40", LINEAR, TILED, 40, 40, 40, 40, 0, 0 },
    { "linear to tiled 40x40, stride 64", LINEAR, TILED, 40, 40, 40, 64, 0, 0 },
    { "linear to tiled 32x64, stride 40", LINEAR, TILED, 32, 64, 32, 40, 0, 0 },
    { "linear to tiled 32x64, stride 72", LINEAR, TILED, 32, 64, 32, 72, 0, 0 },
    { "linear to swizzled 64x64", LINEAR, SWIZZLED, 64, 64, 64, 64, 0, 0 },
    { "linear to swizzled 64x32", LINEAR, SWIZZLED, 64, 32, 64, 64, 0, 0 },
    { "linear to swizzled 16x16 at (16, 16), stride 64", LINEAR, SWIZZLED, 16, 16, 16, 64, 16, 16 },
    { "linear to swizzled 16x16 at (16, 16), stride 16", LINEAR, SWIZZLED, 16, 16, 16, 16, 16, 16 },
    { "linear to swizzled 16x16, stride 64", LINEAR, SWIZZLED, 16, 16, 16, 64, 0, 0 },
    { "tiled to linear 64x64", TILED, LINEAR, 64, 64, 64, 64, 0, 0 },
    { "tiled to linear 32x64, stride 40", TILED, LINEAR, 32, 64, 40, 32, 0, 0 },
    { "tiled to linear 32x64, stride 72", TILED, LINEAR, 32, 64, 72, 32, 0, 0 },
    { "swizzled to linear 64x32", SWIZZLED, LINEAR, 64, 32, 64, 64, 0, 0 },
};

static volatile unsigned int *src_mem, *dst_mem;

static unsigned int spread_bits(unsigned int x) {
    x &= 0xFFFF;
    x = (x | (x << 8)) & 0x00FF00FF;
    x = (x | (x << 4)) & 0x0F0F0F0F;
    x = (x | (x << 2)) & 0x33333333;
    x = (x | (x << 1)) & 0x55555555;
    return x;
}

// Morton order with y in bit 0 over squares of the smaller side, one square after the other
static unsigned int morton(unsigned int x, unsigned int y, unsigned int width, unsigned int height) {
    const unsigned int side = width < height ? width : height;
    unsigned int bits = 0;
    while ((1u << bits) < side)
        bits++;
    const unsigned int square = (x >> bits) | (y >> bits);
    return (square << (2 * bits)) | (spread_bits(x & (side - 1)) << 1) | spread_bits(y & (side - 1));
}

static unsigned int tiled(unsigned int x, unsigned int y, unsigned int tiles_per_row) {
    return (((y / 32) * tiles_per_row + x / 32) << 10) | ((y % 32) << 5) | (x % 32);
}

// The memory index of (x, y) in the destination of tc, by model
static unsigned int dst_model(const struct transfer_case *tc, int model, unsigned int x, unsigned int y) {
    if (tc->dst_type == TILED)
        return tiled(x, y, model == 0 ? (tc->dst_stride + 31) / 32 : tc->dst_stride / 32);
    if (model == 0)
        return morton(x, y, tc->width, tc->height);
    return morton(x, y, tc->dst_stride, tc->dst_stride);
}

static const char *const dst_model_names[2][2] = {
    { "a tiling in rows of the stride rounded up to 32", "a tiling in rows of the stride rounded down to 32" },
    { "Morton order over the copy size", "Morton order over the stride squared" },
};

static void run_case(const struct transfer_case *tc) {
    for (unsigned int i = 0; i < BLOCK_WORDS; i++) {
        src_mem[i] = PATTERN(i);
        dst_mem[i] = FILL;
    }
    const int result = sceGxmTransferCopy(tc->width, tc->height, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE, FORMAT,
                                          tc->src_type, (const void *)src_mem, 0, 0, (int)(tc->src_stride * 4), FORMAT,
                                          tc->dst_type, (void *)dst_mem, tc->dst_x, tc->dst_y,
                                          (int)(tc->dst_stride * 4), NULL, 0, NULL);
    PRINTF(result, "%s: copy", tc->name);
    PRINTF(sceGxmTransferFinish(), "%s: finish", tc->name);
    if (result < 0)
        return;

    int changed = 0;
    for (unsigned int i = 0; i < BLOCK_WORDS; i++)
        changed += dst_mem[i] != FILL;
    PRINTF(changed, "%s: destination words changed", tc->name);

    if (tc->src_type == LINEAR) {
        const int type = tc->dst_type == TILED ? 0 : 1;
        for (int model = 0; model < 2; model++) {
            int matches = 0;
            for (unsigned int y = 0; y < tc->height; y++) {
                for (unsigned int x = 0; x < tc->width; x++) {
                    const unsigned int index = dst_model(tc, model, tc->dst_x + x, tc->dst_y + y);
                    matches += index < BLOCK_WORDS && dst_mem[index] == PATTERN(y * tc->src_stride + x);
                }
            }
            PRINTF(matches, "%s: pixels where %s puts them", tc->name, dst_model_names[type][model]);
        }
        static const unsigned int probes[][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 15, 15 }, { 32, 0 }, { 0, 32 }, { 39, 39 } };
        for (unsigned int p = 0; p < sizeof(probes) / sizeof(probes[0]); p++) {
            const unsigned int x = probes[p][0], y = probes[p][1];
            if (x >= tc->width || y >= tc->height)
                continue;
            int landed = -1;
            for (unsigned int i = 0; i < BLOCK_WORDS && landed < 0; i++) {
                if (dst_mem[i] == PATTERN(y * tc->src_stride + x))
                    landed = (int)i;
            }
            PRINTF(landed, "%s: source (%u, %u) landed at index", tc->name, x, y);
        }
    } else {
        int matches = 0;
        for (unsigned int y = 0; y < tc->height; y++) {
            for (unsigned int x = 0; x < tc->width; x++) {
                const unsigned int index = tc->src_type == TILED ? tiled(x, y, (tc->src_stride + 31) / 32)
                                                                 : morton(x, y, tc->width, tc->height);
                matches += dst_mem[y * tc->dst_stride + x] == PATTERN(index);
            }
        }
        PRINTF(matches, "%s: pixels read from where the %s model puts them", tc->name,
               tc->src_type == TILED ? "tiled" : "Morton");
        PRINTF(dst_mem[1] & 0xFFFF, "%s: index read for (1, 0)", tc->name);
        PRINTF(dst_mem[tc->dst_stride] & 0xFFFF, "%s: index read for (0, 1)", tc->name);
        PRINTF(dst_mem[32] & 0xFFFF, "%s: index read for (32, 0)", tc->name);
        if (tc->height > 32)
            PRINTF(dst_mem[32 * tc->dst_stride] & 0xFFFF, "%s: index read for (0, 32)", tc->name);
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    src_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("make the source memory", error);
    dst_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("make the destination memory", error);
    if (src_mem == NULL || dst_mem == NULL)
        test_exit();

    for (unsigned int c = 0; c < sizeof(cases) / sizeof(cases[0]); c++)
        run_case(&cases[c]);

    test_exit();
    return 0;
}
