// A stopped timer whose count is set past its one shot set event of 1 s, and when the event comes
// once the timer starts. Each case uses a fresh manual reset timer, and the main thread is the only
// thread of the test. The counts are:
// - 2 s, 1 s past the event
// - 2^40 microseconds, about 12 days past the event
// For each the test starts the timer and waits for the event with a 3 s timeout, then prints the
// wait's result, whether it returned under 500 ms after the start, and whether it returned over
// 2.5 s after the start. Each threshold is at least 500 ms from the outcome it tells apart.
//
// On a PS Vita TV on firmware 3.65 the event 1 s past comes at once, the wait returns 0 under 500 ms
// after the start. The event 2^40 microseconds past doesn't come, the wait times out with 0x80028005
// over 2.5 s after the start.
#include "test.h"
#include "threadmgr_extra.h"

#define EVENT_US 1000000

static void run_case(const char *name, SceUInt64 count) {
    SceUInt64 interval = EVENT_US;
    const SceUID timer = sceKernelCreateTimer("far past", EVENT_ATTR_MANUAL_RESET, NULL);
    PRINTF(test_created(timer), "%s: create the timer", name);
    if (timer < 0)
        return;
    PRINTF(sceKernelSetTimerEvent(timer, TIMER_TYPE_SET_EVENT, &interval, 0) == 0, "%s: set the one shot event", name);
    PRINTF(sceKernelSetTimerTimeWide(timer, count) == 0, "%s: set the count while stopped", name);

    SceUInt32 result = 0;
    SceUInt64 user_data = 0;
    SceUInt32 timeout = 3000000;
    const SceUInt64 before = sceKernelGetProcessTimeWide();
    const int start = sceKernelStartTimer(timer);
    const int wait = sceKernelWaitEvent(timer, EVENT_TIMER, &result, &user_data, &timeout);
    const SceUInt64 after = sceKernelGetProcessTimeWide();
    PRINTF(start, "%s: start the timer", name);
    PRINTF(wait, "%s: the wait for the event", name);
    PRINTF((after - before) < 500000, "%s: the wait ended under 500 ms after the start", name);
    PRINTF((after - before) > 2500000, "%s: the wait ended over 2.5 s after the start", name);

    sceKernelStopTimer(timer);
    sceKernelDeleteTimer(timer);
}

int main(void) {
    run_case("1 s past", 2 * EVENT_US);
    run_case("2^40 us past", 1ULL << 40);
    test_exit();
    return 0;
}
