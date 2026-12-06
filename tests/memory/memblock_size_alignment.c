// Where a block goes in the uncached range 0x70000000 to 0x80000000 by its size, which nothing else
// in the app uses, so every address is printed as its offset from 0x70000000. Each case makes a
// 4 KiB USER_RW_UNCACHE block at the start of the empty range, then the block of the case, and frees
// both. The cases, by the size of the second block:
// - 12 KiB, 20 KiB and 96 KiB
// - 3 MiB and 32 MiB
// - 20 KiB asking for a 4 KiB alignment, and 4 KiB asking for 32 KiB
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
    const SceUID block = sceKernelAllocMemBlock("size alignment", type, size, alignment ? &opt : NULL);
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
    static const struct {
        const char *label;
        SceSize size;
        SceSize alignment;
    } cases[] = {
        { "12 KiB", 12 * KIB, 0 },
        { "20 KiB", 20 * KIB, 0 },
        { "96 KiB", 96 * KIB, 0 },
        { "3 MiB", 3 * MIB, 0 },
        { "32 MiB", 32 * MIB, 0 },
        { "20 KiB asking for 4 KiB", 20 * KIB, 4 * KIB },
        { "4 KiB asking for 32 KiB", 4 * KIB, 32 * KIB },
    };
    for (unsigned int n = 0; n < sizeof(cases) / sizeof(cases[0]); n++) {
        const SceUID first = uncached("the 4 KiB block before it", 4 * KIB);
        const SceUID block = make(cases[n].label, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, cases[n].size, cases[n].alignment);
        release(first);
        release(block);
    }

    for (int n = 0; n < result_count; n++) {
        PRINTF(results[n].error, "%s: make it", results[n].label);
        if (results[n].error == 0)
            PRINTF(results[n].offset, "%s: its offset", results[n].label);
    }
    PRINT("every block is freed", freed);
    test_exit();
    return 0;
}
