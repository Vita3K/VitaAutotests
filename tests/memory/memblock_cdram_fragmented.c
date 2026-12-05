// What sceKernelAllocMemBlock returns for CDRAM when the free CDRAM is large enough but no free
// range is. The test fills CDRAM with 256 KiB USER_CDRAM_RW blocks until an allocation fails,
// sorts them by address, and frees every third one, starting with the lowest, so each hole has at
// least two blocks between it and the next one. In that state:
// - a 512 KiB block, which no hole fits, and then how many 256 KiB blocks still fit, which is the
//   number of holes if the failed call took nothing. Those blocks are freed again.
// - a 256 KiB block, which a hole fits, freed right away
// - a 512 KiB block of main memory, to show that only CDRAM is affected
// The join below runs only if every block these cases got was freed again.
// - a 512 KiB block after the test also frees the block right after the lowest hole that has two
//   adjacent blocks right after it, so the joined hole is 512 KiB exactly and the block after it
//   is still allocated
// The free sizes the system reports are never used, since they come in whole MiB. Everything is
// measured first and printed after, so the output file takes no memory in between.
//
// On a PS Vita TV on firmware 3.65 the fill ends with 0x80024309. In the fragmented state the
// 512 KiB CDRAM block also gives 0x80024309, the same error as CDRAM that has run out, and takes
// nothing, since a 256 KiB block still fits in every hole after it. The 256 KiB CDRAM block and the
// 512 KiB main memory block succeed. A hole with two adjacent blocks after it exists, and once the
// first of them is free too a 512 KiB block takes the hole's place and maps all 512 KiB.
#include <psp2/kernel/sysmem.h>
#include <stdint.h>

#include "test.h"

#define KIB 0x400
#define MAX_BLOCKS 1024
#define UNIT (256 * KIB)

typedef struct Block {
    SceUID uid;
    uintptr_t base;
} Block;

static Block blocks[MAX_BLOCKS];
static SceUID probes[MAX_BLOCKS];

// Allocates 256 KiB CDRAM blocks until one fails, frees them, and returns how many fit, or -1 if a
// free fails
static int count_fits(void) {
    int made = 0;
    while (made < MAX_BLOCKS) {
        const SceUID block = sceKernelAllocMemBlock("cdram probe", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, UNIT, NULL);
        if (block < 0)
            break;
        probes[made++] = block;
    }
    int freed = 1;
    for (int i = 0; i < made; i++)
        if (sceKernelFreeMemBlock(probes[i]) < 0)
            freed = 0;
    return freed ? made : -1;
}

int main(void) {
    int made = 0;
    int fill_error = 0;
    int bases_read = 1;
    while (made < MAX_BLOCKS) {
        const SceUID block = sceKernelAllocMemBlock("cdram fill", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, UNIT, NULL);
        if (block < 0) {
            fill_error = block;
            break;
        }
        void *base = NULL;
        if (sceKernelGetMemBlockBase(block, &base) < 0 || !base)
            bases_read = 0;
        blocks[made++] = (Block){ block, (uintptr_t)base };
    }

    // Sort by address, so the holes don't depend on the order the blocks were placed in
    for (int i = 1; i < made; i++) {
        const Block block = blocks[i];
        int j = i;
        while (j > 0 && blocks[j - 1].base > block.base) {
            blocks[j] = blocks[j - 1];
            j--;
        }
        blocks[j] = block;
    }

    int holes = 0;
    int holes_freed = 1;
    for (int i = 0; i < made; i += 3) {
        if (sceKernelFreeMemBlock(blocks[i].uid) < 0) {
            holes_freed = 0;
            continue;
        }
        blocks[i].uid = -1;
        holes++;
    }

    // Every block these cases get is freed again, and the join below needs all of them gone
    int probes_freed = 1;
    const SceUID big = sceKernelAllocMemBlock("cdram 512k", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 2 * UNIT, NULL);
    if (big >= 0 && sceKernelFreeMemBlock(big) < 0)
        probes_freed = 0;
    const int fits_after_big = count_fits();
    if (fits_after_big < 0)
        probes_freed = 0;

    const SceUID small = sceKernelAllocMemBlock("cdram 256k", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, UNIT, NULL);
    if (small >= 0 && sceKernelFreeMemBlock(small) < 0)
        probes_freed = 0;

    const SceUID main_big = sceKernelAllocMemBlock("main 512k", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 2 * UNIT, NULL);
    if (main_big >= 0 && sceKernelFreeMemBlock(main_big) < 0)
        probes_freed = 0;

    // Join the lowest hole that has two adjacent blocks right after it with the first of them, so
    // the block after that stays allocated
    int hole = -1;
    for (int i = 0; bases_read && hole < 0 && i + 2 < made; i += 3) {
        if (blocks[i].uid < 0 && blocks[i + 1].base == blocks[i].base + UNIT && blocks[i + 2].base == blocks[i + 1].base + UNIT)
            hole = i;
    }
    const int layout = probes_freed && hole >= 0;
    int joined = -1;
    int join_freed = 0;
    int joined_freed = 0;
    uintptr_t joined_base = 0;
    SceSize joined_size = 0;
    if (layout && sceKernelFreeMemBlock(blocks[hole + 1].uid) == 0) {
        join_freed = 1;
        blocks[hole + 1].uid = -1;
        joined = sceKernelAllocMemBlock("cdram joined", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 2 * UNIT, NULL);
        void *base = NULL;
        if (joined >= 0 && sceKernelGetMemBlockBase(joined, &base) == 0) {
            joined_base = (uintptr_t)base;
            SceKernelMemBlockInfo info = { .size = sizeof(info) };
            if (sceKernelGetMemBlockInfoByAddr(base, &info) == 0)
                joined_size = info.mappedSize;
        }
        joined_freed = joined >= 0 && sceKernelFreeMemBlock(joined) == 0;
    }

    int cleaned = 1;
    for (int i = 0; i < made; i++)
        if (blocks[i].uid >= 0 && sceKernelFreeMemBlock(blocks[i].uid) < 0)
            cleaned = 0;

    PRINT("fill: the allocation that ends it", fill_error);
    PRINT("fill: more than 6 blocks", made > 6);
    PRINT("fill: every base is read", bases_read);
    PRINT("fragmented: every hole is freed", holes_freed);
    PRINT("fragmented: more than one hole", holes > 1);
    PRINT("fragmented: allocate 512 KiB", test_created(big));
    PRINT("fragmented: then as many 256 KiB blocks fit as there are holes", fits_after_big == holes);
    PRINT("fragmented: allocate 256 KiB", test_created(small));
    PRINT("fragmented: allocate 512 KiB of main memory", test_created(main_big));
    PRINT("fragmented: every block of these cases is freed again", probes_freed);
    PRINT("joined: a hole has two adjacent blocks right after it", layout);
    PRINT("joined: free the block after the hole", join_freed);
    PRINT("joined: allocate 512 KiB", join_freed ? test_created(joined) : -1);
    PRINT("joined: it takes the hole's place", join_freed && joined_base == blocks[hole].base);
    PRINT("joined: it maps 512 KiB", join_freed && joined_size == 2 * UNIT);
    PRINT("joined: free it", joined_freed);
    PRINT("cleanup: every fill block is freed", cleaned);
    test_exit();
    return 0;
}
