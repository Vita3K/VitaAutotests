// Memory block codes passed to sceKernelAllocMemBlock as the type. A code is the value the type
// table maps a type to, and none of these codes is also a type constant. Each case asks for one 4
// KiB block with a code as its type, prints the result, and frees the block if one was made. The
// cases are the codes 0x50608004, 0x60608004, 0x60608006, 0x11608006 and 0x07B0D006.
//
// On a PS Vita TV on firmware 3.65 every code gives 0x80024702 (ILLEGAL_BLOCK_TYPE).
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400

static const SceUInt32 codes[] = {
    0x50608004,
    0x60608004,
    0x60608006,
    0x11608006,
    0x07B0D006,
};

int main(void) {
    for (unsigned int i = 0; i < sizeof(codes) / sizeof(codes[0]); i++) {
        const SceUInt32 code = codes[i];
        const SceUID block = sceKernelAllocMemBlock("code", code, 4 * KIB, NULL);
        if (block >= 0)
            sceKernelFreeMemBlock(block);
        PRINTF(test_created(block), "code 0x%08X as a type", code);
    }
    test_exit();
    return 0;
}
