// Where the parameter buffer that sceGxmInitialize takes lives, seen through the address a CDRAM
// block of the app gets. The cases:
// - a 256 KiB CDRAM block before sceGxmInitialize, freed again, which gives the lowest free address
// - sceGxmInitialize with a 16 MiB parameter buffer, then the same block again, how far above the
//   first its base is, and the find at the first base
// - sceGxmTerminate, then the same block again and how far above the first its base is
// - sceGxmInitialize with a parameter buffer of 0 bytes
//
// On a PS Vita TV on firmware 3.65 the block made after sceGxmInitialize is 16 MiB above the first,
// and the find at the first base gives 0x80022007. After sceGxmTerminate the block is back at the
// first base. sceGxmInitialize with a parameter buffer of 0 bytes gives 0x805B0002.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define BLOCK_SIZE (256 * 1024)

static int initialize(unsigned int parameter_buffer_size) {
    SceGxmInitializeParams init = { 0 };
    init.parameterBufferSize = parameter_buffer_size;
    return sceGxmInitialize(&init);
}

// Makes a CDRAM block and frees it again. Returns its base, or 0.
static unsigned int lowest_free_base(const char *name) {
    const SceUID block = sceKernelAllocMemBlock("probe", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, BLOCK_SIZE, NULL);
    PRINTF(test_created(block), "%s: allocate a CDRAM block", name);
    if (block < 0)
        return 0;
    void *base = NULL;
    sceKernelGetMemBlockBase(block, &base);
    PRINTF(sceKernelFreeMemBlock(block), "%s: free it", name);
    return (unsigned int)base;
}

int main(void) {
    const unsigned int first = lowest_free_base("before the initialize");

    PRINT("initialize with a 16 MiB parameter buffer", initialize(SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE));
    PRINT("after the initialize: its base above the first", lowest_free_base("after the initialize") - first);
    PRINT("after the initialize: the find at the first base", sceKernelFindMemBlockByAddr((void *)first, 0));
    PRINT("terminate", sceGxmTerminate());
    PRINT("after the terminate: its base above the first", lowest_free_base("after the terminate") - first);

    const int result = initialize(0);
    PRINT("initialize with a parameter buffer of 0 bytes", result);
    if (result == 0)
        PRINT("terminate again", sceGxmTerminate());
    test_exit();
    return 0;
}
