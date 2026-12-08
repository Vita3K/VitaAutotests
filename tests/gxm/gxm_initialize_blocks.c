// The memory blocks sceGxmInitialize makes and sceGxmTerminate frees. The test walks the app's
// CDRAM, the uncached partition and the main partition with sceKernelGetMemBlockInfoByAddr before
// sceGxmInitialize, after it, and after sceGxmTerminate. libgxm is initialized with the default
// parameter buffer size and no display queue callback, so no display queue thread is made. The
// test prints:
// - the initialize result, and for each block it adds, in address order: its type, its KiB, and
//   whether sceKernelFindMemBlockByAddr gives a UID for it
// - whether sceGxmGetNotificationRegion lies in one of the added blocks, and its offset there
// - what sceGxmMapMemory gives for the whole of each added block while libgxm is initialized, which
//   is unmapped again when it works
// - the MiB the main, CDRAM and physically contiguous free sizes drop by, and whether the terminate
//   gives them back
// - the terminate result, and how many of the added blocks are still there after it
// - a second initialize and terminate, and whether they add and free the same blocks again
//
// On a PS Vita TV on firmware 3.65 the initialize adds one block the walk finds, a 1 MiB block of
// type 0x0C208060 (USER_RW_UNCACHE) in the uncached partition that the app has a UID for, and the
// notification region is 0x26420 bytes into it. The app can map that block with sceGxmMapMemory
// while libgxm is initialized. The main free size drops by 2 MiB and the CDRAM one
// by 16 MiB, the parameter buffer, which the walk doesn't find. The terminate frees the block and
// gives the free sizes back, and the second initialize puts the block at the same address.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <stdint.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000
#define MAX_BLOCKS 64

typedef struct Block {
    uintptr_t base;
    SceSize size;
    SceUInt32 type;
} Block;

typedef struct Range {
    uintptr_t start;
    uintptr_t end;
} Range;

// The app's CDRAM, the uncached partition and the main partition
static const Range RANGES[] = { { 0x60000000u, 0x68000000u }, { 0x70000000u, 0x80000000u }, { 0x81000000u, 0xA0000000u } };

static Block before[MAX_BLOCKS], after[MAX_BLOCKS], terminated[MAX_BLOCKS], again[MAX_BLOCKS];
// What sceKernelFindMemBlockByAddr gives for each block of after, while libgxm is initialized
static int after_find[MAX_BLOCKS];
// What sceGxmMapMemory gives for each block of after, while libgxm is initialized
static int after_map[MAX_BLOCKS];

// Fills blocks with the blocks of the ranges in address order, and returns how many, or -1 when
// there are more than it holds
static int walk(Block *blocks) {
    int count = 0;
    for (unsigned r = 0; r < sizeof(RANGES) / sizeof(RANGES[0]); r++) {
        for (uintptr_t addr = RANGES[r].start; addr < RANGES[r].end;) {
            SceKernelMemBlockInfo info = { .size = sizeof(info) };
            if (sceKernelGetMemBlockInfoByAddr((void *)addr, &info) != 0) {
                addr += 4 * KIB;
                continue;
            }
            if (count == MAX_BLOCKS)
                return -1;
            blocks[count++] = (Block){ (uintptr_t)info.mappedBase, info.mappedSize, info.type };
            addr = (uintptr_t)info.mappedBase + info.mappedSize;
        }
    }
    return count;
}

static int listed(const Block *blocks, int count, const Block *block) {
    for (int i = 0; i < count; i++)
        if (blocks[i].base == block->base && blocks[i].size == block->size && blocks[i].type == block->type)
            return 1;
    return 0;
}

static SceKernelFreeMemorySizeInfo free_sizes(void) {
    SceKernelFreeMemorySizeInfo info = { .size = sizeof(info) };
    sceKernelGetFreeMemorySize(&info);
    return info;
}

static int initialize(void) {
    SceGxmInitializeParams params = { 0 };
    params.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    return sceGxmInitialize(&params);
}

int main(void) {
    const int before_count = walk(before);
    const SceKernelFreeMemorySizeInfo before_sizes = free_sizes();
    const int initialized = initialize();
    const SceKernelFreeMemorySizeInfo init_sizes = free_sizes();
    const uintptr_t region = (uintptr_t)sceGxmGetNotificationRegion();
    const int after_count = walk(after);
    for (int i = 0; i < after_count; i++) {
        after_find[i] = sceKernelFindMemBlockByAddr((void *)after[i].base, 0);
        if (listed(before, before_count, &after[i]))
            continue;
        after_map[i] = sceGxmMapMemory((void *)after[i].base, after[i].size, SCE_GXM_MEMORY_ATTRIB_RW);
        if (after_map[i] == 0)
            sceGxmUnmapMemory((void *)after[i].base);
    }
    const int terminate = sceGxmTerminate();
    const int terminated_count = walk(terminated);
    const SceKernelFreeMemorySizeInfo terminated_sizes = free_sizes();
    const int initialized_again = initialize();
    const int again_count = walk(again);
    const int terminate_again = sceGxmTerminate();

    PRINT("the walks fit their block limit", before_count >= 0 && after_count >= 0 && terminated_count >= 0 && again_count >= 0);
    PRINT("initialize", initialized);
    int added = 0, still_there = 0, added_again = 0;
    for (int i = 0; i < after_count; i++) {
        const Block *block = &after[i];
        if (listed(before, before_count, block))
            continue;
        PRINTF(block->type, "added block %d: its type", added);
        PRINTF(block->size / KIB, "added block %d: its KiB", added);
        PRINTF(after_find[i] >= 0, "added block %d: the find gives a UID", added);
        PRINTF(after_map[i], "added block %d: map it", added);
        if (region - block->base < block->size) {
            PRINTF(region - block->base, "the notification region's offset in added block %d", added);
        }
        still_there += listed(terminated, terminated_count, block);
        added_again += listed(again, again_count, block);
        added++;
    }
    PRINT("blocks the initialize adds", added);
    PRINT("MiB the main free size drops by", (before_sizes.size_user - init_sizes.size_user) / MIB);
    PRINT("MiB the CDRAM free size drops by", (before_sizes.size_cdram - init_sizes.size_cdram) / MIB);
    PRINT("MiB the physically contiguous free size drops by", (before_sizes.size_phycont - init_sizes.size_phycont) / MIB);
    PRINT("terminate", terminate);
    PRINT("added blocks still there after it", still_there);
    PRINT("the free sizes are back after it", terminated_sizes.size_user == before_sizes.size_user && terminated_sizes.size_cdram == before_sizes.size_cdram && terminated_sizes.size_phycont == before_sizes.size_phycont);
    PRINT("initialize again", initialized_again);
    PRINT("blocks it adds again at the same place", added_again);
    PRINT("terminate again", terminate_again);
    test_exit();
    return 0;
}
