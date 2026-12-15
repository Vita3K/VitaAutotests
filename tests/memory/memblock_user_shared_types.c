// Memory block types with a top byte of 0x0A, asked for with sceKernelAllocMemBlock. Each type is
// asked for with one 4 KiB block named sh. The test prints the result of each call, and whether a
// block was made. Each block that is made is freed. The cases are the types 0x0A90D060, 0x0AB0D060,
// 0x0AA0D060 and 0x0AF0D060.
//
// On a PS Vita TV on firmware 3.65 every type gives 0x80024702 (ILLEGAL_BLOCK_TYPE) and no block is
// made.
#include <psp2/kernel/sysmem.h>

#include "test.h"

static const SceUInt32 codes[] = {
    0x0A90D060,
    0x0AB0D060,
    0x0AA0D060,
    0x0AF0D060,
};

int main(void) {
    for (unsigned int i = 0; i < sizeof(codes) / sizeof(codes[0]); i++) {
        const SceUInt32 type = codes[i];
        const SceUID block = sceKernelAllocMemBlock("sh", type, 0x1000, NULL);
        PRINTF(test_created(block), "type 0x%08X: the result", type);
        PRINTF(block >= 0, "type 0x%08X: a block was made", type);
        if (block >= 0)
            sceKernelFreeMemBlock(block);
    }
    test_exit();
    return 0;
}
