// What sceKernelFreeMemBlockForVM with the UID -1 does to the space that blocks for code share, when
// it is called twice. The first block for code the test makes is 1 MiB, freed with
// sceKernelFreeMemBlockForVM. Then the call is made with -1 twice. Then a 16 MiB block, a 2 MiB block
// and a 1 MiB block are made while the earlier ones are all gone, and the first two are freed again.
// The test prints the result of each call and frees what it made. It stands alone, since a later test
// in the same process would find the space changed.
//
// On a PS Vita TV on firmware 3.65 each call with -1 fails with 0x80020005 (SCE_KERNEL_ERROR_INVALID_ARGUMENT)
// and still takes the size of the block freed first off the space the blocks for code have used, so
// after two calls 2 MiB are given back that were never held. The 16 MiB block and the 2 MiB block are
// then made, and the 1 MiB block fails with 0x80024B0B (SCE_KERNEL_ERROR_MEMBLOCK_OVERFLOW), since
// the three blocks would use 19 MiB and the space is 16 MiB plus the 2 MiB given back.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define MIB 0x100000

// vitasdk has a stub for it but no prototype
int sceKernelFreeMemBlockForVM(SceUID uid);

int main(void) {
    const SceUID first = sceKernelAllocMemBlockForVM("vm first", MIB);
    PRINT("allocate 1 MiB", test_created(first));
    PRINT("free it", first >= 0 ? sceKernelFreeMemBlockForVM(first) : first);
    PRINT("free the UID -1", sceKernelFreeMemBlockForVM(-1));
    PRINT("free the UID -1 again", sceKernelFreeMemBlockForVM(-1));

    const SceUID big = sceKernelAllocMemBlockForVM("vm big", 16 * MIB);
    PRINT("allocate 16 MiB", test_created(big));
    const SceUID mid = sceKernelAllocMemBlockForVM("vm mid", 2 * MIB);
    PRINT("allocate 2 MiB with the 16 MiB live", test_created(mid));
    const SceUID small = sceKernelAllocMemBlockForVM("vm small", MIB);
    PRINT("allocate 1 MiB with both live", test_created(small));

    PRINT("free the 16 MiB block", big >= 0 ? sceKernelFreeMemBlockForVM(big) : big);
    PRINT("free the 2 MiB block", mid >= 0 ? sceKernelFreeMemBlockForVM(mid) : mid);
    if (small >= 0)
        PRINT("free the 1 MiB block", sceKernelFreeMemBlockForVM(small));
    test_exit();
    return 0;
}
