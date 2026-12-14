// USSE maps bigger than 8 MiB, like the 9 MiB cases of gxm_usse_map_arg_order, in an app made for
// system software older than 3.10. The test app is made for 3.57, so the test runs
// gxm_usse_old_app.bin with sceAppMgrLoadExec, a program whose process parameters say 2.00
// (0x02000081), and that program prints the rest of the output.
//
// The block is 16 MiB of USER_RW. For sceGxmMapVertexUsseMemory and then for
// sceGxmMapFragmentUsseMemory, each from the base of the block, and every map that works is unmapped
// again:
// - 8 MiB
// - 8 MiB and 4 KiB, 9 MiB, and the whole 16 MiB
// - 9 MiB from a base that isn't 4 KiB aligned
// - 9 MiB with a NULL offset
// - 4 KiB as a control
//
// On a PS Vita TV on firmware 3.65 the old app gets 0x805B0017 (SCE_GXM_ERROR_DRIVER) for every size
// over 8 MiB, also from the unaligned base, where gxm_usse_map_arg_order shows 0x805B0003
// (SCE_GXM_ERROR_INVALID_VALUE) for an app made for 3.57. 8 MiB and 4 KiB map, and the NULL offset
// gives 0x805B0004 (SCE_GXM_ERROR_INVALID_POINTER). The vertex and fragment calls give the same
// codes.
#include <psp2/appmgr.h>

#include "test.h"

int main(void) {
    PRINT("the test app starts", 0);
    // This returns only when it fails
    PRINT("run the old app", sceAppMgrLoadExec("app0:gxm_usse_old_app.bin", NULL, NULL));
    test_exit();
    return 0;
}
