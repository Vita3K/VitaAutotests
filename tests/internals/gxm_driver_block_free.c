// The app frees the block that holds the notification region while libgxm is initialized. The test
// initializes libgxm with the default parameter buffer size and no display queue callback, finds
// the block with sceKernelFindMemBlockByAddr on sceGxmGetNotificationRegion, and prints:
// - the initialize result, and whether the find gives a UID
// - what sceKernelFreeMemBlock gives for that UID
// - what the find gives after the free, or whether it gives the same UID, what
//   sceKernelGetMemBlockInfoByAddr and sceKernelGetMemBlockBase give for the block then, and
//   whether the notification region stays the same
// - the terminate result, what the find and sceKernelGetMemBlockInfoByAddr give after it, and
//   whether a second initialize puts the notification region at the same address
//
// On a PS Vita TV on firmware 3.65 the free gives 0x80024703 (BLOCK_IN_USE) and the block stays, but
// the app's UID for it goes anyway, so the find and sceKernelGetMemBlockBase give 0x80024501
// (INVALID_UID). The terminate works and the block is still there after it, and the second
// initialize puts the notification region at another address.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

int main(void) {
    SceGxmInitializeParams params = { 0 };
    params.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    PRINT("initialize", sceGxmInitialize(&params));

    volatile unsigned int *const region = sceGxmGetNotificationRegion();
    const SceUID block = sceKernelFindMemBlockByAddr((const void *)region, 0);
    PRINT("the notification region's block has a UID", block >= 0);
    PRINT("free the block", sceKernelFreeMemBlock(block));
    const SceUID found = sceKernelFindMemBlockByAddr((const void *)region, 0);
    PRINT("find after the free, or whether it gives the same UID", found < 0 ? found : found == block);
    SceKernelMemBlockInfo info = { .size = sizeof(info) };
    PRINT("the block's info by address after the free", sceKernelGetMemBlockInfoByAddr((void *)region, &info));
    void *base = NULL;
    PRINT("the block's base by its UID after the free", sceKernelGetMemBlockBase(block, &base));
    PRINT("the notification region stays the same", sceGxmGetNotificationRegion() == region);

    PRINT("terminate", sceGxmTerminate());
    PRINT("find after the terminate", test_created(sceKernelFindMemBlockByAddr((const void *)region, 0)));
    info = (SceKernelMemBlockInfo){ .size = sizeof(info) };
    PRINT("the block's info by address after the terminate", sceKernelGetMemBlockInfoByAddr((void *)region, &info));
    PRINT("initialize again", sceGxmInitialize(&params));
    PRINT("the notification region is at the same address again", sceGxmGetNotificationRegion() == region);
    PRINT("terminate again", sceGxmTerminate());
    test_exit();
    return 0;
}
