// What a USER_RW block of 4 KiB allocated with a unit size (attr 0x2000, word 14 of an option struct
// of size 0x40) takes from the main free size, and where it lands. For each unit the test prints the
// result, the KiB taken, whether the base is a multiple of the unit, the mapped size that the info
// call reports, and whether the free size is back once the block is freed. The last case sets a unit
// in an option struct of size 0x3C. The main free size is measured to 4 KiB with 4 KiB probes, the
// way app_free_sizes does. Everything is measured first and printed after.
//
// On a PS Vita TV on firmware 3.65 each unit of 4 KiB, 64 KiB, 1 MiB and 16 MiB makes the block
// take the whole unit from the main free size, its base is a multiple of the unit, the info call
// reports the unit as the mapped size, and the free gives it all back. The unit in an option struct
// of size 0x3C makes the allocation give 0x80020005 (INVALID_ARGUMENT).
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define UNIT_SIZE 0x2000
#define PROBES 320
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

typedef struct Opt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUInt32 reserved;
    const char *baseBlockName;
    SceUInt32 extra[11];
} Opt;

static SceUID probes[PROBES];

static int reported(void) {
    SceKernelFreeMemorySizeInfo sizes = { .size = sizeof(sizes) };
    sceKernelGetFreeMemorySize(&sizes);
    return sizes.size_user;
}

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
    static const SceSize units[] = { 0x100000, 0x10000, 0x1000, 0x1000000, 0x10000 };
    static const SceSize opt_sizes[] = { 0x40, 0x40, 0x40, 0x40, 0x3C };
    int made[COUNT(units)], taken[COUNT(units)], aligned[COUNT(units)], back[COUNT(units)];
    unsigned mapped[COUNT(units)];
    measure();
    for (unsigned i = 0; i < COUNT(units); i++) {
        Opt opt;
        sceClibMemset(&opt, 0, sizeof(opt));
        opt.size = opt_sizes[i];
        opt.attr = UNIT_SIZE;
        opt.extra[9] = units[i];
        const int before = measure();
        const SceUID block = sceKernelAllocMemBlock("unit", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x1000, (SceKernelAllocMemBlockOpt *)&opt);
        made[i] = test_created(block);
        taken[i] = 0;
        aligned[i] = 0;
        mapped[i] = 0;
        if (block >= 0) {
            taken[i] = before - measure();
            void *base = NULL;
            SceKernelMemBlockInfo info = { .size = sizeof(info) };
            sceKernelGetMemBlockBase(block, &base);
            sceKernelGetMemBlockInfoByAddr(base, &info);
            aligned[i] = ((SceUIntPtr)base & (units[i] - 1)) == 0;
            mapped[i] = info.mappedSize;
            sceKernelFreeMemBlock(block);
        }
        back[i] = measure() == before;
    }
    for (unsigned i = 0; i < COUNT(units); i++) {
        PRINTF(made[i], "unit 0x%X option size 0x%X: allocate", (unsigned)units[i], (unsigned)opt_sizes[i]);
        PRINTF(taken[i] / KIB, "unit 0x%X option size 0x%X: the KiB it takes", (unsigned)units[i], (unsigned)opt_sizes[i]);
        PRINTF(aligned[i], "unit 0x%X option size 0x%X: the base is a multiple of the unit", (unsigned)units[i], (unsigned)opt_sizes[i]);
        PRINTF(mapped[i], "unit 0x%X option size 0x%X: the mapped size", (unsigned)units[i], (unsigned)opt_sizes[i]);
        PRINTF(back[i], "unit 0x%X option size 0x%X: the free size is back after the free", (unsigned)units[i], (unsigned)opt_sizes[i]);
    }
    test_exit();
    return 0;
}
