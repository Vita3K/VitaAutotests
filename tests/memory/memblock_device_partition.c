// Where USER_MAIN_DEVICE_RW blocks go and how many fit. The test makes 1 MiB USER_MAIN_DEVICE_RW
// blocks until one fails, or until 64 are made, keeping them, then makes a 4 KiB one and a 1 MiB
// USER_RW block, then frees them all. Addresses are printed as offsets from 0x80000000. The cases:
// - the first block: its offset
// - whether each block starts where the one before ended
// - the error of the block that fails and how many were made
// - with them held: the main free size compared with 16 MiB, a 4 KiB USER_MAIN_DEVICE_RW block and
//   a 1 MiB USER_RW block
// - after the frees: the first block again, its offset
// Everything is measured first and printed at the end.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000
#define RANGE 0x80000000u
#define MAX_BLOCKS 64

static SceUID blocks[MAX_BLOCKS];

static SceUIntPtr base_of(SceUID block) {
    void *base = NULL;
    if (block < 0 || sceKernelGetMemBlockBase(block, &base) < 0)
        return 0;
    return (SceUIntPtr)base;
}

static int main_free(void) {
    SceKernelFreeMemorySizeInfo info = { .size = sizeof(info) };
    sceKernelGetFreeMemorySize(&info);
    return info.size_user;
}

int main(void) {
    int count = 0;
    int error = 0;
    int adjacent = 1;
    SceUIntPtr first = 0;
    SceUIntPtr next = 0;
    while (count < MAX_BLOCKS) {
        const SceUID block = sceKernelAllocMemBlock("device", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_DEVICE_RW, MIB, NULL);
        if (block < 0) {
            error = block;
            break;
        }
        const SceUIntPtr base = base_of(block);
        if (count == 0)
            first = base;
        else
            adjacent &= base == next;
        next = base + MIB;
        blocks[count++] = block;
    }
    const int main_left = main_free();
    const SceUID small = sceKernelAllocMemBlock("device", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_DEVICE_RW, 4 * KIB, NULL);
    const SceUID cached = sceKernelAllocMemBlock("cached", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, MIB, NULL);
    int freed = 1;
    if (small >= 0)
        freed &= sceKernelFreeMemBlock(small) == 0;
    if (cached >= 0)
        freed &= sceKernelFreeMemBlock(cached) == 0;
    for (int i = 0; i < count; i++)
        freed &= sceKernelFreeMemBlock(blocks[i]) == 0;
    const SceUID again = sceKernelAllocMemBlock("device", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_DEVICE_RW, MIB, NULL);
    const SceUIntPtr again_base = base_of(again);
    if (again >= 0)
        freed &= sceKernelFreeMemBlock(again) == 0;

    PRINT("the first block: its offset", first - RANGE);
    PRINT("each block starts where the one before ended", adjacent);
    PRINT("the block that fails: the error", error);
    PRINT("the blocks made", count);
    PRINT("with them held: the main free size is above 16 MiB", main_left > 16 * MIB);
    PRINT("with them held: a 4 KiB block", small < 0 ? small : 0);
    PRINT("with them held: a 1 MiB USER_RW block", cached < 0 ? cached : 0);
    PRINT("every block is freed", freed);
    PRINT("after the frees: a block", again < 0 ? again : 0);
    PRINT("after the frees: its offset", again_base - RANGE);
    test_exit();
    return 0;
}
