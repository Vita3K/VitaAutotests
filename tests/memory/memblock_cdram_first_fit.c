// Where CDRAM blocks go in the CDRAM range 0x60000000 to 0x68000000, which nothing else in the app
// uses at the start, so every address is printed as its offset from 0x60000000. The cases, each
// starting from empty CDRAM and freeing its blocks at the end:
// - sizes: 256 KiB, then 1 MiB, then 256 KiB asking for a 1 MiB alignment, then 256 KiB, all kept
// - reuse: 512 KiB after freeing the 1 MiB block
// - types: a 256 KiB USER_CDRAM_RW block, then 256 KiB of USER_CDRAM_R and of USER_CDRAM_L1WBWA_RW
// - alignment limits: 256 KiB asking for 128 MiB, and a 4 KiB USER_RW block asking for 32 MiB: the
//   result of each. A CDRAM block asking for more than 128 MiB isn't made here, since its pages are
//   taken before the alignment is refused and stay taken after the app ends.
// Every result is measured first and printed after the frees, since the output file the test writes
// may need memory.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000
#define RANGE 0x60000000u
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
    const SceUID block = sceKernelAllocMemBlock("cdram fit", type, size, alignment ? &opt : NULL);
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

static SceUID cdram(const char *label, SceSize size, SceSize alignment) {
    return make(label, SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, size, alignment);
}

static int freed = 1;

static void release(SceUID block) {
    if (block >= 0)
        freed &= sceKernelFreeMemBlock(block) == 0;
}

int main(void) {
    const SceUID a = cdram("sizes: 256 KiB", 256 * KIB, 0);
    const SceUID b = cdram("sizes: 1 MiB", MIB, 0);
    const SceUID c = cdram("sizes: 256 KiB asking for 1 MiB", 256 * KIB, MIB);
    const SceUID d = cdram("sizes: 256 KiB more", 256 * KIB, 0);
    release(b);
    const SceUID e = cdram("reuse: 512 KiB after freeing the 1 MiB block", 512 * KIB, 0);
    release(a);
    release(c);
    release(d);
    release(e);

    const SceUID f = cdram("types: 256 KiB USER_CDRAM_RW", 256 * KIB, 0);
    const SceUID g = make("types: 256 KiB USER_CDRAM_R", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_R, 256 * KIB, 0);
    const SceUID h = make("types: 256 KiB USER_CDRAM_L1WBWA_RW", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_L1WBWA_RW, 256 * KIB, 0);
    release(f);
    release(g);
    release(h);

    release(cdram("limits: 256 KiB asking for 128 MiB", 256 * KIB, 128 * MIB));
    release(make("limits: 4 KiB USER_RW asking for 32 MiB", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, 32 * MIB));

    for (int n = 0; n < result_count; n++) {
        PRINTF(results[n].error, "%s: make it", results[n].label);
        // The USER_RW block is not in the CDRAM range
        if (results[n].error == 0 && results[n].offset < 0x08000000)
            PRINTF(results[n].offset, "%s: its offset", results[n].label);
    }
    PRINT("every block is freed", freed);
    test_exit();
    return 0;
}
