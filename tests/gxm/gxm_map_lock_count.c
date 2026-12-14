// How many sceGxmMapMemory mappings an app holds, in one block and spread over two, and what
// freeing a block gives with as many as it holds. Each case takes fresh 1 MiB USER_RW_UNCACHE
// blocks:
// - 64 KiB mapped at a block's base, then up to 65535 mappings of size 0 at that base, which with
//   the 64 KiB makes 65536, until one fails. Whether at least 16384 and all 65535 of them worked
//   and the error of the one that failed. Then freeing the block, what its UID finds, whether one
//   unmap of the base works for each map, the error of the unmap after them, and freeing it again.
// - Size 0 at one block's base until a map fails, all unmapped, then 8192 of size 0 at another
//   block's base and size 0 at the first one's base until a map fails, with whether the two
//   together got as many as the first block alone.
// The counts themselves aren't printed, in case they depend on what else the system has mapped.
//
// On a PS Vita TV on firmware 3.65 an app holds fewer than 65536 mappings, more than 16384, and
// the one past them gives 0x805B0017 (DRIVER). The free of the block gives 0x80024703
// (BLOCK_IN_USE), its UID is gone at once (0x80024501), every unmap works and the one after them
// gives 0x805B0017. The mappings in two blocks add up to as many as one block alone holds.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000

#define RW (SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE)

// With the 64 KiB mapping this makes 65536
#define SIZE_ZERO_MAPS 65535

#define OTHER_BLOCK_MAPS 8192

static void display_callback(const void *data) {
    (void)data;
}

static int initialize(void) {
    SceGxmInitializeParams init = { 0 };
    init.displayQueueMaxPendingCount = 2;
    init.displayQueueCallback = display_callback;
    init.displayQueueCallbackDataSize = 4;
    init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    return sceGxmInitialize(&init);
}

static SceUID alloc(void **base) {
    const SceUID uid = sceKernelAllocMemBlock("gxm lock count",
                                              SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, MIB, NULL);
    *base = NULL;
    if (uid >= 0)
        sceKernelGetMemBlockBase(uid, base);
    return uid;
}

// Maps size 0 at base until a map fails or limit of them work, giving how many worked
static int map_size_zero(void *base, int limit, int *error) {
    int count = 0;
    *error = 0;
    while (count < limit) {
        *error = sceGxmMapMemory(base, 0, RW);
        if (*error != 0)
            break;
        count++;
    }
    return count;
}

// Unmaps base until that fails, at most limit times, giving how many worked
static int unmap_all(void *base, int limit, int *error) {
    int count = 0;
    *error = 0;
    while (count < limit) {
        *error = sceGxmUnmapMemory(base);
        if (*error != 0)
            break;
        count++;
    }
    return count;
}

static void one_block(void) {
    void *base;
    const SceUID block = alloc(&base);
    PRINT("one block: allocate it", test_created(block));
    if (block < 0)
        return;

    const int sized = sceGxmMapMemory(base, 64 * KIB, RW);
    PRINT("one block: 64 KiB at the base", sized);
    int error;
    const int count = map_size_zero(base, SIZE_ZERO_MAPS, &error);
    PRINT("one block: at least 16384 of size 0 work", count >= 16384);
    PRINT("one block: all 65535 of size 0 work", count == SIZE_ZERO_MAPS);
    PRINT("one block: the error of the map that fails", error);

    PRINT("one block: free it", sceKernelFreeMemBlock(block));
    void *found = NULL;
    PRINT("one block: the base by its UID", sceKernelGetMemBlockBase(block, &found));

    const int mapped = count + (sized == 0);
    const int unmapped = unmap_all(base, mapped + 1, &error);
    PRINT("one block: one unmap for each map works", unmapped == mapped);
    PRINT("one block: the error of the unmap after them", error);
    PRINT("one block: free it after the unmaps", sceKernelFreeMemBlock(block));
}

static void two_blocks(void) {
    void *base, *other_base;
    const SceUID block = alloc(&base);
    const SceUID other = alloc(&other_base);
    PRINT("two blocks: allocate the first", test_created(block));
    PRINT("two blocks: allocate the other", test_created(other));
    if (block < 0 || other < 0)
        return;

    int error;
    const int alone = map_size_zero(base, SIZE_ZERO_MAPS, &error);
    PRINT("two blocks: the first alone, the error of the map that fails", error);
    unmap_all(base, alone, &error);

    const int in_other = map_size_zero(other_base, OTHER_BLOCK_MAPS, &error);
    PRINT("two blocks: 8192 in the other work", in_other == OTHER_BLOCK_MAPS);
    const int in_first = map_size_zero(base, SIZE_ZERO_MAPS, &error);
    PRINT("two blocks: then the first, the error of the map that fails", error);
    PRINT("two blocks: together as many as the first alone", in_other + in_first == alone);

    const int unmapped = unmap_all(base, in_first, &error) + unmap_all(other_base, in_other, &error);
    PRINT("two blocks: every unmap works", unmapped == in_first + in_other);
    PRINT("two blocks: free the first", sceKernelFreeMemBlock(block));
    PRINT("two blocks: free the other", sceKernelFreeMemBlock(other));
}

int main(void) {
    PRINT("initialize libgxm", initialize());
    one_block();
    two_blocks();
    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
