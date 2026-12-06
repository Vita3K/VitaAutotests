// What sceKernelGetFreeMemorySize gives for main memory once USER_RW blocks have taken all of it.
// The test makes blocks of 16 MiB until one fails, then of 1 MiB, then of 4 KiB, so the last one
// that fails is a 4 KiB block that no free page is left for. Then it reads the free sizes, frees
// every block and reads them again. Everything is measured first and printed after, so the output
// file the test writes doesn't take memory in between.
//
// On a PS Vita TV on firmware 3.65 the 4 KiB block that doesn't fit gives 0x80024302
// (NO_FREE_PHYSICAL_PAGE), and the main free size reads 0xFFE00000 then, the 2 MiB main keeps back
// taken from a free size of 0. The CDRAM free size doesn't change, and every free size is back to
// what it was at the start once the blocks are freed.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000
#define MAX_BLOCKS 512

static SceUID blocks[MAX_BLOCKS];
static int block_count;

static SceKernelFreeMemorySizeInfo free_sizes(void) {
    SceKernelFreeMemorySizeInfo info = { .size = sizeof(info) };
    sceKernelGetFreeMemorySize(&info);
    return info;
}

// Makes blocks of the size until one fails, and returns its error
static int fill(SceSize size) {
    while (block_count < MAX_BLOCKS) {
        const SceUID block = sceKernelAllocMemBlock("exhaust", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, size, NULL);
        if (block < 0)
            return block;
        blocks[block_count++] = block;
    }
    return 0;
}

int main(void) {
    const SceKernelFreeMemorySizeInfo start = free_sizes();
    fill(16 * MIB);
    fill(MIB);
    const int last_error = fill(4 * KIB);
    const SceKernelFreeMemorySizeInfo exhausted = free_sizes();
    int freed = 1;
    for (int i = 0; i < block_count; i++)
        freed &= sceKernelFreeMemBlock(blocks[i]) == 0;
    const SceKernelFreeMemorySizeInfo end = free_sizes();

    PRINT("the 4 KiB block that doesn't fit", last_error);
    PRINT("the main free size then", exhausted.size_user);
    PRINT("the CDRAM free size doesn't change", exhausted.size_cdram == start.size_cdram);
    PRINT("every block is freed", freed);
    PRINT("every free size is back to the start",
        end.size_user == start.size_user && end.size_cdram == start.size_cdram
            && end.size_phycont == start.size_phycont);
    test_exit();
    return 0;
}
