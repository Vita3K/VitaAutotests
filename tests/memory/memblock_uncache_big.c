// Where big USER_RW_UNCACHE blocks go. Blocks of 64 MiB, 128 MiB and 7 MiB (physically contiguous,
// uncached) are made in this order and kept, the way PCSG00506 makes its pools. Addresses are printed
// as comparisons: whether a block is inside the uncached range 0x70000000-0x7FFFFFFF, whether it
// starts where the one before ended, and whether the 128 MiB block is aligned to its size.
//
// A Vita doesn't promise that blocks go one after another, so when all three are made inside the
// uncached range and they don't, the test frees them and ends with test_skip(), before printing anything.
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
    const char *name;
    SceKernelMemBlockType type;
    SceSize size;
    SceUID uid;
    SceUIntPtr base;
} Block;

static int in_uncached_range(const Block *block) {
    return block->base >= UNCACHED_START && block->base < UNCACHED_END && block->size <= UNCACHED_END - block->base;
}

static void alloc(Block *block) {
    block->uid = sceKernelAllocMemBlock(block->name, block->type, block->size, NULL);
    void *base = NULL;
    if (block->uid >= 0 && sceKernelGetMemBlockBase(block->uid, &base) == 0)
        block->base = (SceUIntPtr)base;
}

int main(void) {
    Block blocks[] = {
        { .name = "64 MiB USER_RW_UNCACHE", .type = SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, .size = 64 * MIB },
        { .name = "128 MiB USER_RW_UNCACHE", .type = SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, .size = 128 * MIB },
        { .name = "7 MiB USER_MAIN_PHYCONT_NC_RW", .type = SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, .size = 7 * MIB },
    };
    const int count = sizeof(blocks) / sizeof(blocks[0]);
    // Whether every block was made, has a base and is where it should be, so a skip hides none of that
    int placed = 1;
    for (int i = 0; i < count; i++) {
        alloc(&blocks[i]);
        placed &= blocks[i].uid >= 0 && in_uncached_range(&blocks[i]);
    }

    const int adjacent = blocks[1].base == blocks[0].base + blocks[0].size
        && blocks[2].base == blocks[1].base + blocks[1].size;
    if (placed && !adjacent) {
        for (int i = 0; i < count; i++)
            sceKernelFreeMemBlock(blocks[i].uid);
        test_skip("the blocks are not one after another");
    }

    for (int i = 0; i < count; i++) {
        const Block *block = &blocks[i];
        PRINTF(test_created(block->uid), "%s: allocate", block->name);
        PRINTF(in_uncached_range(block), "%s: it is in the uncached range", block->name);
    }
    PRINTF(adjacent, "the blocks go one after another");
    PRINTF(blocks[1].base % (128 * MIB) == 0, "the 128 MiB block is aligned to 128 MiB");
    test_exit();
    return 0;
}
