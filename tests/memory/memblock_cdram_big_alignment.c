// Where blocks go that ask for an alignment of 16 MiB or more. USER_CDRAM_RW takes alignments up to
// 64 MiB, USER_RW up to 16 MiB. The cases:
// - one 256 KiB USER_CDRAM_RW block and one 4 KiB USER_RW block asking for 1 MiB and for 16 MiB:
//   whether it is made and whether its base is a multiple of the alignment
// - two 256 KiB USER_CDRAM_RW blocks at once asking for 32 MiB, and two asking for 64 MiB: whether
//   both are made, whether the first base is a multiple of 16 MiB and of the alignment, and the KiB
//   from the first base to the second
// Bases are printed only as comparisons and distances, since where the free ranges are depends on
// the app.
//
// On a PS Vita TV on firmware 3.65 every block is made, and the 1 MiB and 16 MiB bases are
// multiples of their alignment. Two CDRAM blocks asking for 32 MiB or 64 MiB start on a multiple of
// 16 MiB that isn't a multiple of the alignment, and the second is exactly the alignment above the
// first. So the alignment counts from the start of the CDRAM range, which isn't on 32 MiB, and not
// from address 0.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000

static SceUID make(SceUInt32 type, SceSize size, SceSize alignment) {
    SceKernelAllocMemBlockOpt opt = {
        .size = sizeof(opt),
        .attr = SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_HAS_ALIGNMENT,
        .alignment = alignment,
    };
    return sceKernelAllocMemBlock("aligned", type, size, &opt);
}

// The block's base, or 0 when the lookup fails or gives no address
static SceUIntPtr base_of(SceUID block) {
    void *base = NULL;
    if (sceKernelGetMemBlockBase(block, &base) < 0)
        return 0;
    return (SceUIntPtr)base;
}

static const struct {
    const char *name;
    SceUInt32 type;
    SceSize size;
    SceSize alignment;
} singles[] = {
    { "USER_CDRAM_RW, 1 MiB", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 256 * KIB, MIB },
    { "USER_CDRAM_RW, 16 MiB", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 256 * KIB, 16 * MIB },
    { "USER_RW, 1 MiB", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, MIB },
    { "USER_RW, 16 MiB", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, 16 * MIB },
};

static const SceSize pairs[] = { 32 * MIB, 64 * MIB };

int main(void) {
    for (unsigned int i = 0; i < sizeof(singles) / sizeof(singles[0]); i++) {
        const SceUID block = make(singles[i].type, singles[i].size, singles[i].alignment);
        PRINTF(test_created(block), "%s: make it", singles[i].name);
        if (block < 0)
            continue;
        const SceUIntPtr base = base_of(block);
        PRINTF(base != 0, "%s: get its base", singles[i].name);
        PRINTF(base != 0 && base % singles[i].alignment == 0, "%s: the base is a multiple of it", singles[i].name);
        PRINTF(sceKernelFreeMemBlock(block), "%s: free it", singles[i].name);
    }
    for (unsigned int i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++) {
        const unsigned int mib = pairs[i] / MIB;
        const SceUID first = make(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 256 * KIB, pairs[i]);
        const SceUID second = make(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 256 * KIB, pairs[i]);
        PRINTF(test_created(first), "two USER_CDRAM_RW, %u MiB: make the first", mib);
        PRINTF(test_created(second), "two USER_CDRAM_RW, %u MiB: make the second", mib);
        if (first >= 0 && second >= 0) {
            const SceUIntPtr first_base = base_of(first);
            const SceUIntPtr second_base = base_of(second);
            PRINTF(first_base != 0 && second_base != 0, "two USER_CDRAM_RW, %u MiB: get both bases", mib);
            if (first_base != 0 && second_base != 0) {
                PRINTF(first_base % (16 * MIB) == 0, "two USER_CDRAM_RW, %u MiB: the first base is a multiple of 16 MiB", mib);
                PRINTF((second_base - first_base) / KIB, "two USER_CDRAM_RW, %u MiB: KiB from the first base to the second", mib);
                PRINTF(first_base % pairs[i] == 0, "two USER_CDRAM_RW, %u MiB: the first base is a multiple of it", mib);
            }
        }
        if (first >= 0)
            PRINTF(sceKernelFreeMemBlock(first), "two USER_CDRAM_RW, %u MiB: free the first", mib);
        if (second >= 0)
            PRINTF(sceKernelFreeMemBlock(second), "two USER_CDRAM_RW, %u MiB: free the second", mib);
    }
    test_exit();
    return 0;
}
