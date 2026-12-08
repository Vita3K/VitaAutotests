// What the app can still do with a USER_RW_UNCACHE block while a render target uses it as its
// driver memory. libgxm is initialized with the default parameter buffer and no display queue. The
// block has the size sceGxmGetRenderTargetMemSize gives for 960 by 544 pixels, one scene per frame
// and no multisampling, and the render target is made in it. While the render target lives, the
// test prints:
// - sceKernelGetMemBlockInfoByAddr at the block's base, and sceKernelFindMemBlockByAddr there, with
//   whether the find gives the block's UID
// - sceGxmMapMemory of the whole block
// The same calls are printed after the render target is destroyed. Then a second render target is
// made in the block, and while it lives:
// - sceKernelFreeMemBlock of the block, and if it works, whether the info call still finds a block
// - last, a CPU read of the block's first word, since a read of memory the app can't reach ends the
//   process, so the output then stops at the line before it
//
// On a PS Vita TV on firmware 3.65, while a render target uses the block, the info call and the
// find at its base give 0x80022007 (VA2PA_FAULT), sceGxmMapMemory gives 0x805B0017 (DRIVER) and
// sceKernelFreeMemBlock gives 0x80024703 (BLOCK_IN_USE). After the destroy the info call works, the
// find gives the block's UID and the map works. The read of the block while the second render
// target lives ends the process with a core dump, so the output stops at the free.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <stdint.h>

#include "test.h"

#define RW (SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE)

static int initialize(void) {
    SceGxmInitializeParams params = { 0 };
    params.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    return sceGxmInitialize(&params);
}

static SceGxmRenderTargetParams target_params(SceUID block) {
    SceGxmRenderTargetParams params = { 0 };
    params.width = 960;
    params.height = 544;
    params.scenesPerFrame = 1;
    params.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
    params.driverMemBlock = block;
    return params;
}

// Prints what the app can do with the block at base
static void access(const char *when, SceUID block, void *base, SceSize size) {
    SceKernelMemBlockInfo info = { .size = sizeof(info) };
    PRINTF(sceKernelGetMemBlockInfoByAddr(base, &info), "%s: the info call at its base", when);
    const SceUID found = sceKernelFindMemBlockByAddr(base, 0);
    PRINTF(found < 0 ? found : 0, "%s: the find at its base", when);
    PRINTF(found == block, "%s: the find gives its UID", when);
    const int mapped = sceGxmMapMemory(base, size, RW);
    PRINTF(mapped, "%s: map it", when);
    if (mapped == 0)
        sceGxmUnmapMemory(base);
}

int main(void) {
    PRINT("initialize libgxm", initialize());
    SceGxmRenderTargetParams params = target_params(-1);
    unsigned int size = 0;
    PRINT("the size call", sceGxmGetRenderTargetMemSize(&params, &size));
    const SceUID block = sceKernelAllocMemBlock("target", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, (size + 0xFFF) & ~0xFFFu, NULL);
    PRINT("allocate the block", test_created(block));
    void *base = NULL;
    sceKernelGetMemBlockBase(block, &base);

    params = target_params(block);
    SceGxmRenderTarget *target = NULL;
    PRINT("create a render target in it", sceGxmCreateRenderTarget(&params, &target));
    access("while it lives", block, base, size);
    PRINT("destroy it", sceGxmDestroyRenderTarget(target));
    access("after the destroy", block, base, size);

    PRINT("create a second one in it", sceGxmCreateRenderTarget(&params, &target));
    const int freed = sceKernelFreeMemBlock(block);
    PRINT("while it lives: free the block", freed);
    if (freed == 0) {
        SceKernelMemBlockInfo info = { .size = sizeof(info) };
        PRINT("after the free: the info call at its base", sceKernelGetMemBlockInfoByAddr(base, &info));
    }
    PRINT("while it lives: read its first word", *(volatile uint32_t *)base != 0xFFFFFFFFu || 1);
    PRINT("destroy the second one", sceGxmDestroyRenderTarget(target));
    if (freed != 0)
        PRINT("free the block", sceKernelFreeMemBlock(block));
    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
