// Blocks whose alignment the kernel refuses, and how much memory each one keeps. A request can be
// refused before its memory is taken, or after. The cases, the last ones most likely to crash:
// - a 256 KiB USER_CDRAM_RW block with an alignment of 0x30000, which is not a power of two
// - a 4 KiB USER_RW block with an alignment of 32 MiB, then one with 64 MiB
// For each the test prints the result and the KiB that the free size of its memory dropped by across
// the call. The CDRAM blocks are measured on the CDRAM free size, the others on the main one. The
// free sizes are measured to the unit of a block, as app_free_sizes does. A block that is made is
// freed after its drop is measured. A drop prints -1 when a free size can't be measured. Each case
// is printed once it is measured, before the next one runs.
//
// On a PS Vita TV on firmware 3.65 every case gives 0x80020005 and no free size drops. Alignments of
// 128 MiB and 256 MiB on USER_CDRAM_RW are left out, since they need the start of CDRAM free, which
// depends on what else holds CDRAM: one run made the 128 MiB block, and its 256 MiB block was refused
// with 0x80020005 and kept its 256 KiB, while other runs gave 0x80024309 for both.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000
#define UNIT_MAIN (4 * KIB)
#define UNIT_CDRAM (256 * KIB)
#define PROBES 320
#define CASES 3

enum Kind { MAIN, CDRAM };

typedef struct Case {
    const char *name;
    enum Kind kind;
    SceUInt32 type;
    SceSize size;
    SceSize alignment;
} Case;

static SceUID probes[PROBES];

static int reported_kind(enum Kind kind) {
    SceKernelFreeMemorySizeInfo sizes = { .size = sizeof(sizes) };
    sceKernelGetFreeMemorySize(&sizes);
    return kind == MAIN ? sizes.size_user : sizes.size_cdram;
}

// The free size of the kind to the unit of its probe blocks, or -1 if it never drops
static int measure(enum Kind kind) {
    const SceUInt32 type = kind == MAIN ? SCE_KERNEL_MEMBLOCK_TYPE_USER_RW : SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW;
    const SceSize unit = kind == MAIN ? UNIT_MAIN : UNIT_CDRAM;
    const int start = reported_kind(kind);
    int made = 0, now = start;
    while (made < PROBES && now == start) {
        const SceUID block = sceKernelAllocMemBlock("free probe", type, unit, NULL);
        if (block < 0)
            break;
        probes[made++] = block;
        now = reported_kind(kind);
    }
    for (int i = 0; i < made; i++)
        sceKernelFreeMemBlock(probes[i]);
    return now == start ? -1 : start + (made - 1) * (int)unit;
}

int main(void) {
    static const Case cases[CASES] = {
        { "USER_CDRAM_RW, 256 KiB, alignment 0x30000", CDRAM, SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 256 * KIB, 0x30000 },
        { "USER_RW, 4 KiB, alignment 32 MiB", MAIN, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, 32 * MIB },
        { "USER_RW, 4 KiB, alignment 64 MiB", MAIN, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, 64 * MIB },
    };
    // A first measure of each kind only warms up, so it isn't printed
    measure(MAIN);
    measure(CDRAM);
    for (int i = 0; i < CASES; i++) {
        SceKernelAllocMemBlockOpt opt = {
            .size = sizeof(opt),
            .attr = SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_HAS_ALIGNMENT,
            .alignment = cases[i].alignment,
        };
        const int before = measure(cases[i].kind);
        const SceUID block = sceKernelAllocMemBlock("aligned", cases[i].type, cases[i].size, &opt);
        const int result = test_created(block);
        const int after = measure(cases[i].kind);
        const int dropped = before < 0 || after < 0 ? -1 : (before - after) / KIB;
        if (block >= 0)
            sceKernelFreeMemBlock(block);

        // Printed before the next case, which may crash an implementation
        PRINTF(result, "%s: allocate", cases[i].name);
        PRINTF(dropped, "%s: the KiB the %s free size dropped by", cases[i].name,
               cases[i].kind == MAIN ? "main" : "CDRAM");
    }
    test_exit();
    return 0;
}
