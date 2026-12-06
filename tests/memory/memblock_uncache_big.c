// Whether big uncached blocks stay in the uncached range 0x70000000-0x7FFFFFFF. Blocks of 64 MiB and
// 128 MiB of USER_RW_UNCACHE and 7 MiB of USER_MAIN_PHYCONT_NC_RW are made in this order and kept, the
// way PCSG00506 makes its pools. The game reads the address of a block from one of them as a signed
// number, so it fails when the block is at 0x80000000 or more. Then the 64 MiB block is freed and a
// 96 MiB USER_RW_UNCACHE block is made. Nothing here depends on where in the range the blocks go, since
// a Vita doesn't promise that.
//
// On a PS Vita TV on firmware 3.65 the 64 MiB and 7 MiB blocks are made in the uncached range, but the
// 128 MiB block fails with 0x80024302 (NO_FREE_PHYSICAL_PAGE). Uncached blocks take from the main
// budget (memblock_uncache_budget), and the test app has under 128 MiB of free main memory. The
// 96 MiB block fits once the 64 MiB one is freed, and is made in the uncached range.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define MIB 0x100000

#define UNCACHED_START 0x70000000u
#define UNCACHED_END 0x80000000u

static SceUID alloc(const char *name, SceKernelMemBlockType type, SceSize size) {
    const SceUID uid = sceKernelAllocMemBlock(name, type, size, NULL);
    PRINTF(test_created(uid), "%s: allocate", name);
    void *ptr = NULL;
    const SceUIntPtr base = uid >= 0 && sceKernelGetMemBlockBase(uid, &ptr) == 0 ? (SceUIntPtr)ptr : 0;
    const int in_range = base >= UNCACHED_START && base < UNCACHED_END && size <= UNCACHED_END - base;
    PRINTF(in_range, "%s: it is in the uncached range", name);
    return uid;
}

int main(void) {
    const SceUID small = alloc("64 MiB USER_RW_UNCACHE", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 64 * MIB);
    const SceUID big = alloc("128 MiB USER_RW_UNCACHE", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 128 * MIB);
    const SceUID phycont = alloc("7 MiB USER_MAIN_PHYCONT_NC_RW", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, 7 * MIB);
    PRINTF(sceKernelFreeMemBlock(small), "free the 64 MiB block");
    const SceUID retry = alloc("96 MiB USER_RW_UNCACHE once the 64 MiB one is freed", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 96 * MIB);
    const SceUID held[] = { big, phycont, retry };
    for (unsigned i = 0; i < sizeof(held) / sizeof(held[0]); i++)
        if (held[i] >= 0)
            sceKernelFreeMemBlock(held[i]);
    test_exit();
    return 0;
}
