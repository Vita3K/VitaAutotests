// The module list call with lists shorter than the module count, and with no list. The cases:
// - a list with room for 128 entries: the return
// - a list with room for one entry: the return, and whether num is 1
// - a list with room for no entries: the return and num
// - a call with no list, last since it passes NULL pointers: whether the module count is positive,
//   and whether the first case's num is the count when it is under 128, and 128 when it is not
// No UID is printed, since UID values depend on the process.
//
// On a PS Vita TV on firmware 3.65 every call returns 0. A list with room for one entry gives num
// 1, and a list with room for none gives num 0. The module count is positive, and the num of the
// list with room for 128 is that count, or 128 for a larger count.
#include <psp2/kernel/modulemgr.h>

#include "test.h"

int main(void) {
    SceUID uids[128];
    SceSize num = 128;
    int ret = sceKernelGetModuleList(0xFF, uids, &num);
    const SceSize listed = num;
    PRINT("the return for a list with room for 128", ret);

    if (listed > 0) {
        SceUID one[1];
        SceSize one_num = 1;
        ret = sceKernelGetModuleList(0xFF, one, &one_num);
        PRINT("the return for a list with room for 1", ret);
        PRINT("num is 1 after a list with room for 1", one_num == 1);
    }

    SceUID none[128];
    SceSize zero_num = 0;
    ret = sceKernelGetModuleList(0xFF, none, &zero_num);
    PRINT("the return for a list with room for 0", ret);
    PRINT("num after a list with room for 0", zero_num);

    // A call with no list, run last since it passes NULL pointers
    const int total = sceKernelGetModuleList(0xFF, NULL, NULL);
    PRINT("the module count is positive", total > 0);
    PRINT("num is the module count or 128", listed == (SceSize)(total < 128 ? total : 128));

    test_exit();
    return 0;
}
