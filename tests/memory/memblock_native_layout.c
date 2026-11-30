// How the memory layer places blocks, in the cases a native backend has to match. The cases:
// - three blocks of 0x10000 bytes of USER_RW, then the first and the third freed and two more blocks
//   of 0x10000 bytes: whether the new ones take the freed bases, lowest first
// - the base alignment of USER_RW blocks of 0x3000, 0x30000, 0x50000, 0x180000, 0x1000000 and
//   0x2000000 bytes allocated with no options, each after a 4 KiB block that was just allocated, so
//   the placement can't be lucky. The base is checked against the largest power of two not above
//   the size, up to 1 MiB.
// - a USER_MAIN_DEVICE_RW block of 0x1000 bytes and then one of 0x40000 bytes, which are placed in
//   the 0x80000000 region, where the first sits at 0x80020000 and the second at 0x80040000
// - the info call for addresses that no process can map: 0, 0x40000000, 0x50000000, 0x5FFFFFFC and
//   0x60000000
//
// On a PS Vita TV on firmware 3.65 a freed range is the lowest place that fits, so the fourth block
// takes the base of the first and the fifth the base of the third, and the three first blocks are
// in rising order. A block is aligned to the largest power of two not above its size, up to 1 MiB,
// so 0x3000 bytes are aligned to 0x2000, 0x30000 to 0x20000, 0x50000 to 0x40000 and the larger sizes
// to 1 MiB. The device blocks are in the 0x80 region at the two bases above. The info call gives
// 0x80022007 (SCE_KERNEL_ERROR_VA2PA_FAULT) for every address that is below 0x60000000, and for
// 0x60000000 while no CDRAM block is there.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000

static void *base_of(SceUID block) {
    void *base = NULL;
    sceKernelGetMemBlockBase(block, &base);
    return base;
}

static void first_fit(void) {
    SceUID blocks[3];
    SceUIntPtr bases[3];
    for (int i = 0; i < 3; i++) {
        blocks[i] = sceKernelAllocMemBlock("fit", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x10000, NULL);
        PRINTF(test_created(blocks[i]), "first fit: allocate block %d", i);
        bases[i] = (SceUIntPtr)base_of(blocks[i]);
    }
    PRINT("first fit: the second block is above the first", bases[1] > bases[0]);
    PRINT("first fit: the third block is above the second", bases[2] > bases[1]);

    PRINT("first fit: free the first block", sceKernelFreeMemBlock(blocks[0]));
    PRINT("first fit: free the third block", sceKernelFreeMemBlock(blocks[2]));
    const SceUID d = sceKernelAllocMemBlock("fit", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x10000, NULL);
    const SceUID e = sceKernelAllocMemBlock("fit", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x10000, NULL);
    PRINT("first fit: allocate the fourth block", test_created(d));
    PRINT("first fit: allocate the fifth block", test_created(e));
    PRINT("first fit: the fourth block takes the first one's base", bases[0] != 0 && (SceUIntPtr)base_of(d) == bases[0]);
    PRINT("first fit: the fifth block takes the third one's base", bases[2] != 0 && (SceUIntPtr)base_of(e) == bases[2]);

    sceKernelFreeMemBlock(d);
    sceKernelFreeMemBlock(e);
    sceKernelFreeMemBlock(blocks[1]);
}

static void default_alignment(SceSize size, SceSize alignment) {
    const SceUID spacer = sceKernelAllocMemBlock("spacer", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, NULL);
    const SceUID block = sceKernelAllocMemBlock("aligned", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, size, NULL);
    PRINTF(test_created(block), "0x%X bytes: allocate", size);
    if (block >= 0)
        PRINTF(base_of(block) != NULL && (SceUIntPtr)base_of(block) % alignment == 0, "0x%X bytes: the base is aligned to 0x%X", size, alignment);
    if (block >= 0)
        sceKernelFreeMemBlock(block);
    if (spacer >= 0)
        sceKernelFreeMemBlock(spacer);
}

static void device_blocks(void) {
    const SceUID first = sceKernelAllocMemBlock("device", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_DEVICE_RW, 4 * KIB, NULL);
    const SceUID second = sceKernelAllocMemBlock("device", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_DEVICE_RW, 0x40000, NULL);
    PRINT("device: allocate 0x1000 bytes", test_created(first));
    PRINT("device: allocate 0x40000 bytes", test_created(second));
    const SceUIntPtr first_base = (SceUIntPtr)base_of(first);
    const SceUIntPtr second_base = (SceUIntPtr)base_of(second);
    PRINT("device: the first block is in the 0x80 region", first_base >> 24 == 0x80);
    PRINT("device: the second block is in the 0x80 region", second_base >> 24 == 0x80);
    PRINT("device: the first block is at 0x80020000", first_base == 0x80020000);
    PRINT("device: the second block is at 0x80040000", second_base == 0x80040000);
    if (first >= 0)
        sceKernelFreeMemBlock(first);
    if (second >= 0)
        sceKernelFreeMemBlock(second);
}

static void hole_info(SceUIntPtr address) {
    SceKernelMemBlockInfo info = { .size = sizeof(info) };
    PRINTF(sceKernelGetMemBlockInfoByAddr((void *)address, &info), "info of 0x%08X", (unsigned)address);
}

int main(void) {
    first_fit();

    default_alignment(0x3000, 0x2000);
    default_alignment(0x30000, 0x20000);
    default_alignment(0x50000, 0x40000);
    default_alignment(0x180000, MIB);
    default_alignment(0x1000000, MIB);
    default_alignment(0x2000000, MIB);

    device_blocks();

    hole_info(0);
    hole_info(0x40000000);
    hole_info(0x50000000);
    hole_info(0x5FFFFFFC);
    hole_info(0x60000000);

    test_exit();
    return 0;
}
