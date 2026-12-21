// How much CDRAM a USER_CDRAM_RW block takes with the PHYCONT attribute (0x200000), next to the same
// sizes without it. The sizes are 256 KiB, 768 KiB and 1280 KiB. The cases:
// - each size with no options
// - each size with an option struct of size 0x14 and attr 0x200000
// The CDRAM free size is measured to 256 KiB with USER_CDRAM_RW probes, as app_free_sizes does. For
// each case the test prints whether the block is made, the KiB the CDRAM free size dropped by, the
// mapped size that the info call reports, and whether the free size is back once the block is freed.
// Everything is measured first and printed after. A size from a failed measure prints -1, and a
// failed measure never counts as the free size being back.
//
// On a PS Vita TV on firmware 3.65 every block is made, with and without PHYCONT, and the CDRAM free
// size drops by exactly the block's size, 256, 768 and 1280 KiB. The mapped size is the block's size
// and the free size is back after the free.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define UNIT (256 * KIB)
#define PHYCONT 0x200000
#define PROBES 320
#define FORMS 2
#define SIZES 3

typedef struct AllocOpt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUInt32 reserved;
    const char *baseBlockName;
} AllocOpt;

static SceUID probes[PROBES];

static int reported(void) {
    SceKernelFreeMemorySizeInfo sizes = { .size = sizeof(sizes) };
    sceKernelGetFreeMemorySize(&sizes);
    return sizes.size_cdram;
}

static int measure(void) {
    const int start = reported();
    int made = 0, now = start;
    while (made < PROBES && now == start) {
        const SceUID block = sceKernelAllocMemBlock("free probe", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, UNIT, NULL);
        if (block < 0)
            break;
        probes[made++] = block;
        now = reported();
    }
    for (int i = 0; i < made; i++)
        sceKernelFreeMemBlock(probes[i]);
    return now == start ? -1 : start + (made - 1) * UNIT;
}

int main(void) {
    static const SceSize sizes[SIZES] = { 256 * KIB, 768 * KIB, 1280 * KIB };
    int made[FORMS][SIZES], dropped[FORMS][SIZES], back[FORMS][SIZES];
    SceSize mapped[FORMS][SIZES];
    measure();
    for (int form = 0; form < FORMS; form++) {
        for (int i = 0; i < SIZES; i++) {
            AllocOpt opt = { .size = 0x14, .attr = PHYCONT };
            const int before = measure();
            const SceUID block = sceKernelAllocMemBlock("cdram", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, sizes[i], form ? (SceKernelAllocMemBlockOpt *)&opt : NULL);
            made[form][i] = test_created(block);
            dropped[form][i] = 0;
            mapped[form][i] = 0;
            back[form][i] = 0;
            if (block >= 0) {
                const int during = measure();
                dropped[form][i] = before < 0 || during < 0 ? -1 : (before - during) / KIB;
                void *base = NULL;
                SceKernelMemBlockInfo info = { .size = sizeof(info) };
                sceKernelGetMemBlockBase(block, &base);
                sceKernelGetMemBlockInfoByAddr(base, &info);
                mapped[form][i] = info.mappedSize;
                sceKernelFreeMemBlock(block);
            }
            const int after = measure();
            back[form][i] = before >= 0 && after == before;
        }
    }
    for (int form = 0; form < FORMS; form++) {
        for (int i = 0; i < SIZES; i++) {
            const char *kind = form ? "with PHYCONT" : "without PHYCONT";
            PRINTF(made[form][i], "%u KiB %s: allocate", (unsigned)(sizes[i] / KIB), kind);
            PRINTF(dropped[form][i], "%u KiB %s: the KiB the CDRAM free size dropped by", (unsigned)(sizes[i] / KIB), kind);
            PRINTF(mapped[form][i], "%u KiB %s: the mapped size", (unsigned)(sizes[i] / KIB), kind);
            PRINTF(back[form][i], "%u KiB %s: the free size is back after the free", (unsigned)(sizes[i] / KIB), kind);
        }
    }
    test_exit();
    return 0;
}
