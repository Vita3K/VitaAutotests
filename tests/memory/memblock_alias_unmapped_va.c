// Whether an alias opened with sceKernelOpenMemBlock and flags 0x30 keeps its address range from
// new blocks after its original is freed with the usual free. A 64 KiB ENABLE_OPEN block is made
// and opened with 0x30, then the original is freed while the alias is open. The cases:
// - the alias's base by its UID, and a find by the alias's base
// - 16 new 64 KiB USER_RW blocks, then all of them freed, printing how many were made, whether
//   any has the alias's base and whether any range overlaps the alias's range
// - the alias closed, then the same 16 blocks again, with the same checks
// A freed range isn't always reused, so the checks cover all the new blocks and not one block in
// particular. The round after the close shows that new blocks do reach the range once it is free.
// A find prints 0 when it gives the alias, the error when it fails and 1 when it gives another
// UID. The overlap check covers the whole 64 KiB of each range.
//
// On a PS Vita TV on firmware 3.65 the alias keeps its base by UID while a find by it gives
// 0x80022007. No new block overlaps the alias's range before the close. After the close a new
// block takes the alias's base, so the range stays taken until the close.
#include <psp2/kernel/sysmem.h>

#include <stdint.h>

#include "test.h"

#define KIB 0x400
#define SIZE (64 * KIB)
#define CANDIDATES 16
#define ENABLE_OPEN 0x4000

// The option struct games pass, which ends at strBaseBlockName
typedef struct AllocOpt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUInt32 reserved;
    const char *baseBlockName;
} AllocOpt;

static int find_result(const void *base, SceUID block) {
    const SceUID found = sceKernelFindMemBlockByAddr(base, 0);
    return found == block ? 0 : found < 0 ? found : 1;
}

// Whether the 64 KiB ranges at a and b share a byte
static int overlaps(uintptr_t a, uintptr_t b) {
    return a < b + SIZE && b < a + SIZE;
}

// Makes up to CANDIDATES 64 KiB blocks, checks their bases against the alias's base, frees them
// all and prints the results
static void make_and_compare(const char *round_name, const void *alias_base) {
    SceUID uids[CANDIDATES];
    int made = 0, same = 0, overlap = 0;
    for (int i = 0; i < CANDIDATES; i++) {
        uids[i] = sceKernelAllocMemBlock("alias va new", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, SIZE, NULL);
        void *base = NULL;
        if (uids[i] < 0 || sceKernelGetMemBlockBase(uids[i], &base) < 0 || !base)
            continue;
        made++;
        same |= base == alias_base;
        overlap |= overlaps((uintptr_t)base, (uintptr_t)alias_base);
    }
    for (int i = 0; i < CANDIDATES; i++)
        if (uids[i] >= 0)
            sceKernelFreeMemBlock(uids[i]);
    PRINTF(made, "%s: blocks made", round_name);
    PRINTF(same, "%s: a new block has the alias's base", round_name);
    PRINTF(overlap, "%s: a new block overlaps the alias's range", round_name);
}

int main(void) {
    AllocOpt opt = { .size = sizeof(opt), .attr = ENABLE_OPEN };
    const SceUID original = sceKernelAllocMemBlock("alias va", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
                                                   SIZE, (SceKernelAllocMemBlockOpt *)&opt);
    PRINT("allocate the original", test_created(original));
    const SceUID alias = original >= 0 ? sceKernelOpenMemBlock("alias va", 0x30) : original;
    PRINT("open the alias", test_created(alias));
    if (alias < 0) {
        if (original >= 0)
            sceKernelFreeMemBlock(original);
        test_exit();
        return 0;
    }
    void *alias_base = NULL;
    sceKernelGetMemBlockBase(alias, &alias_base);

    const int free_original = sceKernelFreeMemBlock(original);
    void *by_uid = NULL;
    const int base_by_uid = sceKernelGetMemBlockBase(alias, &by_uid);
    const int find_alias = find_result(alias_base, alias);
    PRINT("free the original", free_original);
    PRINT("the alias's base by its UID", base_by_uid);
    PRINT("find the alias by its base", find_alias);

    make_and_compare("before the close", alias_base);

    const int closed = sceKernelCloseMemBlock(alias);
    PRINT("close the alias", closed);

    make_and_compare("after the close", alias_base);
    test_exit();
    return 0;
}
