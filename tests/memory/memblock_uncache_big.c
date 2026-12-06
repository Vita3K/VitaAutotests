// Whether big uncached blocks stay in the uncached range 0x70000000-0x7FFFFFFF. Blocks of 64 MiB and
// 128 MiB of USER_RW_UNCACHE and 7 MiB of USER_MAIN_PHYCONT_NC_RW are made in this order and kept, the
// way PCSG00506 makes its pools. The game reads the address of a block from one of them as a signed
// number, so it fails when the block is at 0x80000000 or more. Nothing here depends on where in the
// range the blocks go, since a Vita doesn't promise that.
//
// On a PS Vita TV on firmware 3.65 all three are made in the uncached range. They went one after
// another, at 0x70000000, 0x74000000 and 0x7C000000, so the 128 MiB block isn't aligned to its size.
// memblock_native_layout has how far a block is aligned by its size.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define MIB 0x100000

#define UNCACHED_START 0x70000000u
#define UNCACHED_END 0x80000000u

static void alloc(const char *name, SceKernelMemBlockType type, SceSize size) {
    const SceUID uid = sceKernelAllocMemBlock(name, type, size, NULL);
    PRINTF(test_created(uid), "%s: allocate", name);
    void *ptr = NULL;
    const SceUIntPtr base = uid >= 0 && sceKernelGetMemBlockBase(uid, &ptr) == 0 ? (SceUIntPtr)ptr : 0;
    const int in_range = base >= UNCACHED_START && base < UNCACHED_END && size <= UNCACHED_END - base;
    PRINTF(in_range, "%s: it is in the uncached range", name);
}

int main(void) {
    alloc("64 MiB USER_RW_UNCACHE", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 64 * MIB);
    alloc("128 MiB USER_RW_UNCACHE", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 128 * MIB);
    alloc("7 MiB USER_MAIN_PHYCONT_NC_RW", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, 7 * MIB);
    test_exit();
    return 0;
}
