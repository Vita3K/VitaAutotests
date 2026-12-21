// What a USER_RW block takes from the main free size when it is made with a unit size (attr 0x2000,
// with the unit in word 14 of an option struct of size 0x40) and its size is larger than the unit
// and not a multiple of it. The unit is 0x10000 and the sizes are 0x11000, 0x18000, 0x20000 and
// 0x21000. The 0x20000 case is a multiple of the unit, as a control. For each size the test prints
// the result of the allocate, the KiB the block takes from the main free size, whether the base is
// a multiple of the unit, the mapped size that the info call reports, and whether the free size is
// back once the block is freed. The main free size is measured to 4 KiB with 4 KiB probes, the way
// memblock_unit_charge does. Everything is measured first and printed after.
//
// On a PS Vita TV on firmware 3.65 every block is made at a base that is a multiple of the unit,
// and the free size is back after each free. The sizes 0x11000, 0x18000 and 0x20000 each map
// 0x20000 and take 128 KiB. The size 0x21000 maps 0x30000 and takes 192 KiB.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define UNIT 0x10000
#define UNIT_ATTR 0x2000
#define PROBES 256
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

// The option struct, with the unit in word 14
typedef struct Opt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUInt32 reserved;
    const char *baseBlockName;
    SceUInt32 extra[11];
} Opt;

static SceUID probes[PROBES];

// The main free size that an app sees
static int reported(void) {
    SceKernelFreeMemorySizeInfo sizes = { .size = sizeof(sizes) };
    sceKernelGetFreeMemorySize(&sizes);
    return sizes.size_user;
}

// The main free size to 4 KiB, found by making 4 KiB probes until the reported size changes, and
// freeing every probe before it returns
static int measure(void) {
    const int start = reported();
    int made = 0, now = start;
    while (made < PROBES && now == start) {
        const SceUID block = sceKernelAllocMemBlock("free probe", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, NULL);
        if (block < 0)
            break;
        probes[made++] = block;
        now = reported();
    }
    for (int i = 0; i < made; i++)
        sceKernelFreeMemBlock(probes[i]);
    return now == start ? -1 : start + (made - 1) * 4 * KIB;
}

int main(void) {
    static const SceSize sizes[] = { 0x11000, 0x18000, 0x20000, 0x21000 };
    int made[COUNT(sizes)], taken[COUNT(sizes)], aligned[COUNT(sizes)], back[COUNT(sizes)];
    unsigned mapped[COUNT(sizes)];
    measure();
    for (unsigned i = 0; i < COUNT(sizes); i++) {
        Opt opt;
        sceClibMemset(&opt, 0, sizeof(opt));
        opt.size = 0x40;
        opt.attr = UNIT_ATTR;
        opt.extra[9] = UNIT;
        const int before = measure();
        const SceUID block = sceKernelAllocMemBlock("unit", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, sizes[i], (SceKernelAllocMemBlockOpt *)&opt);
        made[i] = test_created(block);
        taken[i] = 0;
        aligned[i] = 0;
        mapped[i] = 0;
        if (block >= 0) {
            // The main free size taken by the block, measured while the block is still made
            taken[i] = before - measure();
            void *base = NULL;
            SceKernelMemBlockInfo info = { .size = sizeof(info) };
            sceKernelGetMemBlockBase(block, &base);
            sceKernelGetMemBlockInfoByAddr(base, &info);
            aligned[i] = ((SceUIntPtr)base & (UNIT - 1)) == 0;
            mapped[i] = info.mappedSize;
            sceKernelFreeMemBlock(block);
        }
        back[i] = measure() == before;
    }
    for (unsigned i = 0; i < COUNT(sizes); i++) {
        PRINTF(made[i], "unit 0x%X, size 0x%X: allocate", (unsigned)UNIT, (unsigned)sizes[i]);
        PRINTF(taken[i] / KIB, "unit 0x%X, size 0x%X: the KiB it takes", (unsigned)UNIT, (unsigned)sizes[i]);
        PRINTF(aligned[i], "unit 0x%X, size 0x%X: the base is a multiple of the unit", (unsigned)UNIT, (unsigned)sizes[i]);
        PRINTF(mapped[i], "unit 0x%X, size 0x%X: the mapped size", (unsigned)UNIT, (unsigned)sizes[i]);
        PRINTF(back[i], "unit 0x%X, size 0x%X: the free size is back after the free", (unsigned)UNIT, (unsigned)sizes[i]);
    }
    test_exit();
    return 0;
}
