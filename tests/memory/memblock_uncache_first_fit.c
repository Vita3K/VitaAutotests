// Where blocks go in the uncached range 0x70000000 to 0x80000000, which nothing else in the app
// uses, so every address is printed as its offset from 0x70000000. The cases, each starting from an
// empty range and freeing its blocks at the end:
// - sizes: a 4 KiB block, then 64 KiB, then 4 KiB, then 12 KiB, then 3 MiB, then 4 KiB asking for a
//   16 MiB alignment, all kept
// - reuse: a 64 KiB block in a 64 KiB hole that a free left
// - big blocks: 32 MiB, then 48 MiB
// - merging: three 1 MiB blocks, the first two freed, then a 2 MiB block
// - other types in the range: a 4 KiB block, then a 1 MiB USER_MAIN_PHYCONT_NC_RW block and a 4 KiB
//   USER_MAIN_CDIALOG_NC_RW block
// Every result is measured first and printed after the frees, since the output file the test writes
// may need memory.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000
#define RANGE 0x70000000u
#define MAX_RESULTS 32

typedef struct {
    const char *label;
    int error;
    SceUIntPtr offset;
} Result;

static Result results[MAX_RESULTS];
static int result_count;

// Makes a block, records where it went, and returns its UID or the error
static SceUID make(const char *label, SceUInt32 type, SceSize size, SceSize alignment) {
    SceKernelAllocMemBlockOpt opt = {
        .size = sizeof(opt),
        .attr = SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_HAS_ALIGNMENT,
        .alignment = alignment,
    };
    const SceUID block = sceKernelAllocMemBlock("first fit", type, size, alignment ? &opt : NULL);
    Result *result = &results[result_count++];
    result->label = label;
    result->error = block < 0 ? block : 0;
    result->offset = 0;
    void *base = NULL;
    // A base that can't be read is the error, so no offset is printed for it
    if (block >= 0) {
        const int got = sceKernelGetMemBlockBase(block, &base);
        if (got < 0)
            result->error = got;
        else
            result->offset = (SceUIntPtr)base - RANGE;
    }
    return block;
}

static SceUID uncached(const char *label, SceSize size) {
    return make(label, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size, 0);
}

static int freed = 1;

static void release(SceUID block) {
    if (block >= 0)
        freed &= sceKernelFreeMemBlock(block) == 0;
}

int main(void) {
    const SceUID a = uncached("sizes: 4 KiB", 4 * KIB);
    const SceUID b = uncached("sizes: 64 KiB", 64 * KIB);
    const SceUID c = uncached("sizes: 4 KiB after the 64 KiB one", 4 * KIB);
    const SceUID d = uncached("sizes: 12 KiB", 12 * KIB);
    const SceUID e = uncached("sizes: 3 MiB", 3 * MIB);
    const SceUID f = make("sizes: 4 KiB asking for 16 MiB", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 4 * KIB, 16 * MIB);
    release(b);
    const SceUID g = uncached("reuse: 64 KiB after freeing the 64 KiB one", 64 * KIB);
    release(a);
    release(c);
    release(d);
    release(e);
    release(f);
    release(g);

    const SceUID h = uncached("big: 32 MiB", 32 * MIB);
    const SceUID i = uncached("big: 48 MiB", 48 * MIB);
    release(h);
    release(i);

    const SceUID x = uncached("merge: first 1 MiB", MIB);
    const SceUID y = uncached("merge: second 1 MiB", MIB);
    const SceUID z = uncached("merge: third 1 MiB", MIB);
    release(x);
    release(y);
    const SceUID w = uncached("merge: 2 MiB after freeing the first two", 2 * MIB);
    release(z);
    release(w);

    const SceUID j = uncached("types: 4 KiB", 4 * KIB);
    const SceUID k = make("types: 1 MiB USER_MAIN_PHYCONT_NC_RW", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, MIB, 0);
    const SceUID l = make("types: 4 KiB USER_MAIN_CDIALOG_NC_RW", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_CDIALOG_NC_RW, 4 * KIB, 0);
    release(j);
    release(k);
    release(l);

    for (int n = 0; n < result_count; n++) {
        PRINTF(results[n].error, "%s: make it", results[n].label);
        if (results[n].error == 0)
            PRINTF(results[n].offset, "%s: its offset", results[n].label);
    }
    PRINT("every block is freed", freed);
    test_exit();
    return 0;
}
