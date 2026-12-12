// What the app's free of a render target's driver memory block does while the render target lives,
// and what is left of the block after the destroy. The block is a 4 MiB USER_RW_UNCACHE block and
// the render target is 960 by 544 with one scene per frame. The steps:
// - the free of the block while the render target lives, then a find by the block's address, its
//   info by address and its base by UID
// - the destroy, then the find and the info by address again, and a second free
// - the app's free main memory before the block is made, after it is made, after the free and
//   after the destroy, printed as how much less than at the start
//
// On a PS Vita TV on firmware 3.65 the free gives 0x80024703 (BLOCK_IN_USE) and takes the block's
// UID: its base by UID and the second free give 0x80024501 (INVALID_UID). The find and the info
// by address give 0x80022007 while the render target lives and after the destroy. The block's
// 4 MiB stay taken from the app's free main memory after the free and after the destroy.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define MIB 0x100000

static unsigned int free_main(void) {
    SceKernelFreeMemorySizeInfo info = { .size = sizeof(info) };
    sceKernelGetFreeMemorySize(&info);
    return info.size_user;
}

int main(void) {
    SceGxmInitializeParams init = { 0 };
    init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    PRINT("initialize", sceGxmInitialize(&init));

    const unsigned int start = free_main();
    const SceUID block = sceKernelAllocMemBlock("gxm render target", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 4 * MIB, NULL);
    PRINT("make the block", test_created(block));
    void *base = NULL;
    sceKernelGetMemBlockBase(block, &base);
    PRINT("main memory taken with the block made", start - free_main());

    SceGxmRenderTargetParams params = { 0 };
    params.width = 960;
    params.height = 544;
    params.scenesPerFrame = 1;
    params.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
    params.driverMemBlock = block;
    SceGxmRenderTarget *target = NULL;
    PRINT("create the render target", sceGxmCreateRenderTarget(&params, &target));

    PRINT("free the block", sceKernelFreeMemBlock(block));
    const SceUID found = sceKernelFindMemBlockByAddr(base, 0);
    PRINT("find after the free, or whether it gives the same UID", found < 0 ? found : found == block);
    SceKernelMemBlockInfo info = { .size = sizeof(info) };
    PRINT("the block's info by address after the free", sceKernelGetMemBlockInfoByAddr(base, &info));
    void *again = NULL;
    PRINT("the block's base by its UID after the free", sceKernelGetMemBlockBase(block, &again));
    PRINT("main memory taken after the free", start - free_main());

    PRINT("destroy the render target", sceGxmDestroyRenderTarget(target));
    PRINT("find after the destroy", test_created(sceKernelFindMemBlockByAddr(base, 0)));
    info = (SceKernelMemBlockInfo){ .size = sizeof(info) };
    PRINT("the block's info by address after the destroy", sceKernelGetMemBlockInfoByAddr(base, &info));
    PRINT("free the block again", sceKernelFreeMemBlock(block));
    PRINT("main memory taken after the destroy", start - free_main());

    PRINT("terminate", sceGxmTerminate());
    test_exit();
    return 0;
}
