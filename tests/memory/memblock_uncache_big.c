// Where big USER_RW_UNCACHE blocks go. Blocks of 64 MiB, 128 MiB and 7 MiB (physically contiguous,
// uncached) are made in this order and kept, the way PCSG00506 makes its pools. Addresses are printed
// as comparisons: whether a block is inside the uncached range 0x70000000-0x80000000, whether it
// starts where the one before ended, and whether the 128 MiB block is aligned to its size.
//
// On a PS Vita TV on firmware 3.65 all three are inside the uncached range and each starts where the
// one before ended, so the 128 MiB block is not aligned to 128 MiB. The game reads the address of a
// block from its own pool as a signed number and fails when it is 0x80000000 or more.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define MIB 0x100000

#define UNCACHED_START 0x70000000u
#define UNCACHED_END 0x80000000u

typedef struct Block {
    SceUIntPtr base;
    SceSize size;
} Block;

static Block alloc(const char *name, SceKernelMemBlockType type, SceSize size) {
    Block block = { 0, size };
    const SceUID uid = sceKernelAllocMemBlock(name, type, size, NULL);
    PRINTF(test_created(uid), "%s: allocate", name);
    void *base = NULL;
    if (uid >= 0 && sceKernelGetMemBlockBase(uid, &base) == 0)
        block.base = (SceUIntPtr)base;
    PRINTF(block.base >= UNCACHED_START && block.base < UNCACHED_END && size <= UNCACHED_END - block.base, "%s: it is in the uncached range", name);
    return block;
}

int main(void) {
    const Block small = alloc("64 MiB USER_RW_UNCACHE", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 64 * MIB);
    const Block big = alloc("128 MiB USER_RW_UNCACHE", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 128 * MIB);
    const Block nc = alloc("7 MiB USER_MAIN_PHYCONT_NC_RW", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, 7 * MIB);

    PRINTF(big.base == small.base + small.size, "the 128 MiB block starts where the 64 MiB block ended");
    PRINTF(nc.base == big.base + big.size, "the 7 MiB block starts where the 128 MiB block ended");
    PRINTF(big.base % (128 * MIB) == 0, "the 128 MiB block is aligned to 128 MiB");
    test_exit();
    return 0;
}
