// What uncached blocks take from the free sizes sceKernelGetFreeMemorySize gives, and whether
// uncached memory has a budget of its own. The cases:
// - one 16 MiB block each of USER_RW, USER_RW_UNCACHE and USER_MAIN_PHYCONT_NC_RW, and one 1 MiB
//   USER_MAIN_PHYCONT_RW block, made alone and freed again: the MiB each takes from the main, CDRAM
//   and physically contiguous free sizes
// - 16 MiB USER_RW_UNCACHE blocks made until one fails, kept: the error of the one that fails,
//   whether the MiB they hold are within 16 MiB below the free main memory at the start, which is the
//   reported main size plus the 2 MiB it keeps back and under 1 MiB of rounding, and whether the
//   main free size is then under 16 MiB
// - with those still held, one 16 MiB USER_RW block: its result
// Sizes that depend on the app are printed only as comparisons. Everything is measured first and
// printed once every block is freed, since the output file the test writes may need memory.
//
// On a PS Vita TV on firmware 3.65 the USER_RW and USER_RW_UNCACHE blocks each take 16 MiB from main
// and nothing else, the PHYCONT_NC block takes 16 MiB and the PHYCONT block 1 MiB from the physically
// contiguous size only. The uncached blocks stop with 0x80024302 (NO_FREE_PHYSICAL_PAGE) within
// 16 MiB of the free main memory at the start, the main free size is then under 16 MiB, and the USER_RW
// block fails with 0x80024302 too. So uncached blocks take from the same budget as main.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define MIB 0x100000
#define MAX_BLOCKS 64

typedef struct {
    const char *name;
    SceUInt32 type;
    SceSize size;
    int error;
    int main;
    int cdram;
    int phycont;
} Lone;

static SceKernelFreeMemorySizeInfo free_sizes(void) {
    SceKernelFreeMemorySizeInfo info = { .size = sizeof(info) };
    sceKernelGetFreeMemorySize(&info);
    return info;
}

static Lone lones[] = {
    { "USER_RW, 16 MiB", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 16 * MIB, 0, 0, 0, 0 },
    { "USER_RW_UNCACHE, 16 MiB", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 16 * MIB, 0, 0, 0, 0 },
    { "USER_MAIN_PHYCONT_NC_RW, 16 MiB", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, 16 * MIB, 0, 0, 0, 0 },
    { "USER_MAIN_PHYCONT_RW, 1 MiB", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_RW, MIB, 0, 0, 0, 0 },
};

static SceUID held[MAX_BLOCKS];

int main(void) {
    for (unsigned int i = 0; i < sizeof(lones) / sizeof(lones[0]); i++) {
        Lone *lone = &lones[i];
        const SceKernelFreeMemorySizeInfo before = free_sizes();
        const SceUID block = sceKernelAllocMemBlock("budget", lone->type, lone->size, NULL);
        const SceKernelFreeMemorySizeInfo during = free_sizes();
        lone->error = block < 0 ? block : 0;
        if (block >= 0)
            sceKernelFreeMemBlock(block);
        lone->main = (before.size_user - during.size_user) / MIB;
        lone->cdram = (before.size_cdram - during.size_cdram) / MIB;
        lone->phycont = (before.size_phycont - during.size_phycont) / MIB;
    }

    const SceKernelFreeMemorySizeInfo start = free_sizes();
    int count = 0;
    int last_error = 0;
    while (count < MAX_BLOCKS) {
        const SceUID block = sceKernelAllocMemBlock("uncached", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 16 * MIB, NULL);
        if (block < 0) {
            last_error = block;
            break;
        }
        held[count++] = block;
    }
    const SceKernelFreeMemorySizeInfo full = free_sizes();
    const SceUID extra = sceKernelAllocMemBlock("cached", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 16 * MIB, NULL);
    if (extra >= 0)
        sceKernelFreeMemBlock(extra);
    for (int i = 0; i < count; i++)
        sceKernelFreeMemBlock(held[i]);
    const SceKernelFreeMemorySizeInfo end = free_sizes();

    for (unsigned int i = 0; i < sizeof(lones) / sizeof(lones[0]); i++) {
        const Lone *lone = &lones[i];
        PRINTF(lone->error, "%s: make it", lone->name);
        PRINTF(lone->main, "%s: MiB it takes from main", lone->name);
        PRINTF(lone->cdram, "%s: MiB it takes from CDRAM", lone->name);
        PRINTF(lone->phycont, "%s: MiB it takes from physically contiguous", lone->name);
    }
    PRINT("16 MiB uncached blocks until one fails: the error", last_error);
    PRINT("16 MiB uncached blocks until one fails: the cap of blocks is not reached", count < MAX_BLOCKS);
    const SceSize held = (SceSize)count * 16 * MIB;
    // The free memory is the reported main size plus the 2 MiB it keeps back, plus under 1 MiB more
    const long long free_low = (long long)(int)start.size_user + 2 * MIB;
    const long long free_high = free_low + MIB;
    PRINT("16 MiB uncached blocks until one fails: they hold within 16 MiB below the free main memory at the start",
        (long long)held < free_high && (long long)held + 16 * MIB > free_low);
    PRINT("with them held: the main free size is under 16 MiB", (int)full.size_user < (int)(16 * MIB));
    PRINT("with them held: a 16 MiB USER_RW block", extra < 0 ? extra : 0);
    PRINT("every free size is back to the start",
        end.size_user == start.size_user && end.size_cdram == start.size_cdram
            && end.size_phycont == start.size_phycont);
    test_exit();
    return 0;
}
