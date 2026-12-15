// A stopped timer whose count is set to 0xFFFFFFFFFFFFFFFF, which is -1 as 64 bits, and what the
// timer does when it is started. The timer has a one shot set event of 1 s. Both cases use the same
// manual reset timer, and the main thread is the only thread of the test. The cases:
// - stopped, the count set to -1: whether the set returns 0 as the old count, whether the count
//   reads back as set, and whether the remaining time is the event's interval plus one microsecond
// - started, then a wait with a 3 s timeout: whether the wait returns 0, and whether it returns
//   between 750 ms and 1.5 s after the start
// Each time is a comparison, and each threshold is at least 250 ms from the outcome it tells apart.
//
// On a PS Vita TV on firmware 3.65 every check holds: the set returns 0, the count reads back as
// -1, the remaining time is the interval plus one microsecond, and once started the wait returns 0
// between 750 ms and 1.5 s after the start.
#include "test.h"
#include "threadmgr_extra.h"

#define EVENT_US 1000000

int main(void) {
    SceUInt64 interval = EVENT_US;
    const SceUID timer = sceKernelCreateTimer("count minus one", EVENT_ATTR_MANUAL_RESET, NULL);
    PRINT("create the timer", test_created(timer));
    if (timer < 0) {
        test_exit();
        return 0;
    }

    PRINT("set the one shot event", sceKernelSetTimerEvent(timer, TIMER_TYPE_SET_EVENT, &interval, 0) == 0);

    // The count is set while the timer is stopped, so the set returns the old count, which is 0
    PRINT("set the count to -1 while stopped", sceKernelSetTimerTimeWide(timer, 0xFFFFFFFFFFFFFFFFULL) == 0);
    PRINT("the count reads back as -1", sceKernelGetTimerTimeWide(timer) == 0xFFFFFFFFFFFFFFFFULL);

    // The remaining time is the interval minus the count, so it is the interval plus one microsecond
    SceKernelSysClock left = 0;
    PRINT("the remaining time call", sceKernelGetTimerEventRemainingTime(timer, &left) == 0);
    PRINT("the remaining time is the interval plus one microsecond", left == EVENT_US + 1);

    // The start is read right before the start call, and the wait's end is read right after the wait
    // Nothing is printed between them, so the output time isn't part of the measure
    SceUInt32 result = 0;
    SceUInt64 user_data = 0;
    SceUInt32 timeout = 3000000;
    const SceUInt64 before = sceKernelGetProcessTimeWide();
    const int start = sceKernelStartTimer(timer);
    const int wait = sceKernelWaitEvent(timer, EVENT_TIMER, &result, &user_data, &timeout);
    const SceUInt64 after = sceKernelGetProcessTimeWide();
    PRINT("start the timer", start == 0);
    PRINT("the wait for the event returns 0", wait == 0);
    PRINT("the wait ended over 750 ms after the start", (after - before) > 750000);
    PRINT("the wait ended under 1.5 s after the start", (after - before) < 1500000);

    sceKernelStopTimer(timer);
    sceKernelDeleteTimer(timer);

    test_exit();
    return 0;
}
