// sceKernelOpenMemBlock with a name that no block holds, and with several flag words. The test
// prints the error code of each open. The cases, in order:
// - the missing name with flags 0x10
// - the missing name with flags 0x30
// - the missing name with flags 0
// - the missing name with flags 0x20
// - the missing name with flags 0xFFFF
// - the missing name with flags 0x40
// Each line prints the error code of the open, or 0 if the open made a block to close.
// The name is a literal string that the test never creates.
//
// On a PS Vita TV on firmware 3.65 the opens with flags 0x10 and 0x30 give 0x8002450A
// (UID_CANNOT_FIND_BY_NAME). The opens with flags 0x0, 0x20, 0xFFFF and 0x40 give 0x80020005
// (INVALID_ARGUMENT).
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define MISSING_NAME "open missing flag order"

static void open_missing(int flags) {
    const SceUID block = sceKernelOpenMemBlock(MISSING_NAME, flags);
    PRINTF(test_created(block), "open a missing name with flags 0x%X", (unsigned)flags);
    if (block >= 0)
        sceKernelCloseMemBlock(block);
}

int main(void) {
    open_missing(0x10);
    open_missing(0x30);
    open_missing(0);
    open_missing(0x20);
    open_missing(0xFFFF);
    open_missing(0x40);
    test_exit();
    return 0;
}
