// Which error the timer calls give for a NULL output through a UID opened from an openable timer
// whose creating UID was deleted. The cases, in the order the test runs them:
// - an openable timer opened by its name as U, then its creating UID deleted. Through U: get the
//   info with a size of 0x60 into a struct with room behind it, then, with a NULL output, get the
//   time, get the base, get the remaining time, cancel with a NULL count, and get the info with a
//   NULL struct.
// - a second openable timer, not deleted until the end, with its creating UID: get the time, the
//   remaining time and the info, each with a NULL output or struct.
// The calls with a NULL output run last, so a call that crashes on one loses nothing before it.
// Then U is closed and the second timer is deleted.
//
// On a PS Vita TV on firmware 3.65 the create and open of the timer, the delete of its creating
// UID, and the create and delete of the second timer all return 0. Through U, the info call with
// a size of 0x60 gives 0x80028241 (UNKNOWN_TIMER_ID), and so do the cancel with a NULL count and
// the close. The time, base and remaining time calls with a NULL output, and the info call with
// a NULL struct, give 0x80020006 (ILLEGAL_ADDR). On the second timer, the time and remaining time
// calls with a NULL output, and the info call with a NULL struct, give the same 0x80020006.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define DEAD_NAME "Dead opened timer"
#define LIVE_NAME "Live timer"

// The info struct of the size 0x60 case, with room behind it in case a call writes past its size
static union {
    TimerInfo info;
    unsigned char bytes[0x100];
} info_buf;

int main(void) {
    const SceUID creating = sceKernelCreateTimer(DEAD_NAME, SCE_KERNEL_ATTR_OPENABLE, NULL);
    const SceUID opened = sceKernelOpenTimer(DEAD_NAME);
    PRINT("create the openable timer", test_created(creating));
    PRINT("open the timer by its name", test_created(opened));
    PRINT("delete the creating UID", sceKernelDeleteTimer(creating));

    const SceUID live = sceKernelCreateTimer(LIVE_NAME, SCE_KERNEL_ATTR_OPENABLE, NULL);
    PRINT("create the live openable timer", test_created(live));

    sceClibMemset(&info_buf, 0xEE, sizeof(info_buf));
    info_buf.info.size = 0x60;
    PRINT("info through the opened UID with a size of 0x60",
        sceKernelGetTimerInfo(opened, &info_buf.info));

    // The NULL output calls last
    PRINT("get the time through the opened UID with a NULL output",
        sceKernelGetTimerTime(opened, NULL));
    PRINT("get the base through the opened UID with a NULL output",
        sceKernelGetTimerBase(opened, NULL));
    PRINT("get the remaining time through the opened UID with a NULL output",
        sceKernelGetTimerEventRemainingTime(opened, NULL));
    PRINT("cancel through the opened UID with a NULL count", sceKernelCancelTimer(opened, NULL));
    PRINT("info through the opened UID with a NULL struct", sceKernelGetTimerInfo(opened, NULL));
    PRINT("get the time of the live timer with a NULL output", sceKernelGetTimerTime(live, NULL));
    PRINT("get the remaining time of the live timer with a NULL output",
        sceKernelGetTimerEventRemainingTime(live, NULL));
    PRINT("info of the live timer with a NULL struct", sceKernelGetTimerInfo(live, NULL));

    PRINT("close the opened UID", sceKernelCloseTimer(opened));
    PRINT("delete the live timer", sceKernelDeleteTimer(live));
    test_exit();
    return 0;
}
