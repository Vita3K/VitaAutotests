// Which unit sizes a USER_RW block takes with attr 0x2000 and a unit in word 14 of an option struct
// of size 0x40. Each case prints the result of the allocation, and for a block that is made, its
// mapped size and whether its base is a multiple of the unit, and then frees it. The cases:
// - unit 0x800 with a block of 0x1000
// - unit 0x1800 with a block of 0x3000
// - unit 0x3000 with a block of 0x6000
// - unit 0x2000 with a block of 0x4000
//
// On a PS Vita TV on firmware 3.65 every case gives 0x80020005 (INVALID_ARGUMENT), the power of two
// unit 0x2000 too, and no block is made.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define CASES 4
#define ATTR_HAS_UNIT_SIZE 0x2000

typedef struct Opt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUInt32 reserved;
    const char *baseBlockName;
    SceUInt32 extra[11];
} Opt;

int main(void) {
    static const SceSize units[CASES] = { 0x800, 0x1800, 0x3000, 0x2000 };
    static const SceSize sizes[CASES] = { 0x1000, 0x3000, 0x6000, 0x4000 };
    int results[CASES], multiples[CASES];
    unsigned mapped[CASES];
    for (int i = 0; i < CASES; i++) {
        Opt opt;
        sceClibMemset(&opt, 0, sizeof(opt));
        opt.size = 0x40;
        opt.attr = ATTR_HAS_UNIT_SIZE;
        opt.extra[9] = units[i];
        const SceUID block = sceKernelAllocMemBlock("unit", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, sizes[i], (SceKernelAllocMemBlockOpt *)&opt);
        results[i] = test_created(block);
        multiples[i] = 0;
        mapped[i] = 0;
        if (block >= 0) {
            void *base = NULL;
            SceKernelMemBlockInfo info = { .size = sizeof(info) };
            sceKernelGetMemBlockBase(block, &base);
            sceKernelGetMemBlockInfoByAddr(base, &info);
            multiples[i] = (SceUIntPtr)base % units[i] == 0;
            mapped[i] = info.mappedSize;
            sceKernelFreeMemBlock(block);
        }
    }
    for (int i = 0; i < CASES; i++) {
        PRINTF(results[i], "unit 0x%X block 0x%X: allocate", (unsigned)units[i], (unsigned)sizes[i]);
        PRINTF(mapped[i], "unit 0x%X block 0x%X: the mapped size", (unsigned)units[i], (unsigned)sizes[i]);
        PRINTF(multiples[i], "unit 0x%X block 0x%X: the base is a multiple of the unit", (unsigned)units[i], (unsigned)sizes[i]);
    }
    test_exit();
    return 0;
}
