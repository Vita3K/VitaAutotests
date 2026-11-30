// sceKernelSyncVMDomain on a 1 MiB block for code, with the domain closed, for ranges that start before
// the block, that end after it and that fit inside it. The cases:
// - the range from 4 KiB below the block, 4 KiB long
// - the range of 8 KiB that starts 4 KiB below the block's end
// - the range from the base, 1 MiB and 4 KiB long
// - the range from 4 KiB above the base, 1 MiB long, which ends 4 KiB past the end
// - the whole block, the first 4 KiB and the last 4 KiB, which fit
// Every range has a length above 0, since a sync of 0 bytes never returns, and the UID is the block's,
// since a sync with an unknown UID never returns either.
//
// On a PS Vita TV on firmware 3.65 a range that starts below the block or ends past it fails with
// 0x80024B09 (SCE_KERNEL_ERROR_MEMBLOCK_RANGE_ERROR), and a range inside the block, up to the whole
// block, gives 0.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000

// vitasdk has a stub for it but no prototype
int sceKernelFreeMemBlockForVM(SceUID uid);

int main(void) {
    const SceUID block = sceKernelAllocMemBlockForVM("vm sync", MIB);
    PRINT("allocate 1 MiB", test_created(block));
    if (block < 0) {
        test_exit();
        return 0;
    }
    char *base = NULL;
    PRINT("get the base", sceKernelGetMemBlockBase(block, (void **)&base));

    PRINT("sync from 4 KiB below the block, 4 KiB", sceKernelSyncVMDomain(block, base - 4 * KIB, 4 * KIB));
    PRINT("sync 8 KiB from 4 KiB below the end", sceKernelSyncVMDomain(block, base + MIB - 4 * KIB, 8 * KIB));
    PRINT("sync 1 MiB and 4 KiB from the base", sceKernelSyncVMDomain(block, base, MIB + 4 * KIB));
    PRINT("sync 1 MiB from 4 KiB above the base", sceKernelSyncVMDomain(block, base + 4 * KIB, MIB));
    PRINT("sync the whole block", sceKernelSyncVMDomain(block, base, MIB));
    PRINT("sync the first 4 KiB", sceKernelSyncVMDomain(block, base, 4 * KIB));
    PRINT("sync the last 4 KiB", sceKernelSyncVMDomain(block, base + MIB - 4 * KIB, 4 * KIB));

    PRINT("free the block", sceKernelFreeMemBlockForVM(block));
    test_exit();
    return 0;
}
