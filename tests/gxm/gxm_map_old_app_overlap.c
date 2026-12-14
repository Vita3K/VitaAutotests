// sceGxmMapMemory ranges that touch an existing mapping, like gxm_map_enclose, in an app made for
// system software older than 2.10. The test app is made for 3.57, so the test runs gxm_old_app.bin
// with sceAppMgrLoadExec, a program whose process parameters say 2.00 (0x02000081), and that program
// prints the rest of the output.
//
// The block is 1 MiB of USER_RW_UNCACHE with the 64 KiB at 256 KiB mapped first. Every map that works
// is unmapped again. The cases:
// - the same 64 KiB, 32 KiB inside it, and size 0 at its base, inside it and at its end
// - 96 KiB that start inside it, and 96 KiB that end inside it
// - 128 KiB that start before it and end at its end, 192 KiB that start before it and end after it,
//   and the whole block, which all enclose it
// - the 64 KiB right before it and the 64 KiB right after it, which only touch it
// - the whole block once the first mapping is gone
// Then, at 512 KiB, where nothing is mapped: size 0 twice, 64 KiB, size 0 once more, and four unmaps.
//
// On a PS Vita TV on firmware 3.65 the old app gets the results gxm_map_enclose and gxm_map_size_zero
// show for an app made for 3.57, but for one: size 0 at the base of a mapping fails with 0x805B0017
// (SCE_GXM_ERROR_DRIVER), where the newer app maps it. Every range that encloses the mapping fails.
// At 512 KiB the two size 0 mappings come first, and then the 64 KiB and one more size 0 map too.
#include <psp2/appmgr.h>

#include "test.h"

int main(void) {
    PRINT("the test app starts", 0);
    // This returns only when it fails
    PRINT("run the old app", sceAppMgrLoadExec("app0:gxm_old_app.bin", NULL, NULL));
    test_exit();
    return 0;
}
