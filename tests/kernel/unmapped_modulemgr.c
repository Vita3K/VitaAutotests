// Module manager calls given an address that no memory block maps for the app. The address is the
// base of a 64 KiB USER_RW block freed right before the call, which is then in no block, as the
// test checks first with sceKernelFindMemBlockByAddr. Nothing that could make a block runs between
// the free and the call. The cases:
// - sceKernelGetModuleInfo of the app's own module with the info there
// - sceKernelLoadModule and sceKernelLoadStartModule with the path there
// Each case prints the result, and a load that returned a module is unloaded at once. The user
// library passes the info and the path straight to the system call without reading them.
//
// On a PS Vita TV on firmware 3.65 the freed block's base is in no block (0x80022007, VA2PA_FAULT),
// and the three calls fail with 0x80022005 (INVALID_MEMORY_ACCESS) and make no module.
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400

// Allocates a block and frees it, and returns its base, which is in no block until the next
// allocation
static void *unmapped(void) {
    const SceUID block
        = sceKernelAllocMemBlock("unmapped modules", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 64 * KIB, NULL);
    void *base = NULL;
    sceKernelGetMemBlockBase(block, &base);
    sceKernelFreeMemBlock(block);
    return base;
}

int main(void) {
    const SceUID self = sceKernelGetModuleIdByAddr((void *)main);
    PRINT("find the base of a freed block", sceKernelFindMemBlockByAddr(unmapped(), 0));

    PRINT("module info there", sceKernelGetModuleInfo(self, unmapped()));

    SceUID module = sceKernelLoadModule(unmapped(), 0, NULL);
    PRINT("load a module, the path there", module);
    if (module >= 0)
        sceKernelUnloadModule(module, 0, NULL);

    module = sceKernelLoadStartModule(unmapped(), 0, NULL, 0, NULL, NULL);
    PRINT("load and start a module, the path there", module);
    if (module >= 0)
        sceKernelStopUnloadModule(module, 0, NULL, 0, NULL, NULL);

    test_exit();
    return 0;
}
