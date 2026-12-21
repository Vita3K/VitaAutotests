// The base time and current time in a timer's info through a start, a stop, a set of the time while
// stopped and a start again, compared with sceKernelGetTimerBaseWide, sceKernelGetTimerTimeWide and
// the process time P, read before and after each call where it matters. The steps:
// - started: whether the info base time is the timer's base, whether the base lies between the P
//   reads around the start, and whether the info base time plus current time lies between the P
//   reads around the info call
// - 300 ms running, then stopped: whether the info base time and current time are both the count,
//   whether the base reads 0, and whether the count is at least 300 ms and under 550 ms
// - the time set to 5 s while stopped: whether the call gives back the count, whether the info base
//   time and current time are both 5 s, and whether the base reads 0
// - started again: whether the info base time is the timer's base, whether the base plus 5 s lies
//   between the P reads around the start, whether the info base time plus current time lies between
//   the P reads around the info call, and whether the current time is at least 5 s and under 5.25 s
// Every step is measured first and printed after the last one, since a print takes milliseconds.
//
// On a PS Vita TV on firmware 3.65 every comparison holds. While the timer runs the info base time
// is the timer's base and the current time is P minus it, and while it is stopped both are the
// count.
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define SET_US 5000000ULL

typedef struct Step {
    int result;
    TimerInfo info;
    SceUInt64 info_before;
    SceUInt64 info_after;
    SceUInt64 base;
    SceUInt64 time;
} Step;

// Reads the info between two P reads, then the base and the time
static void read_step(SceUID timer, Step *step) {
    step->info.size = sizeof(step->info);
    step->info_before = sceKernelGetProcessTimeWide();
    sceKernelGetTimerInfo(timer, &step->info);
    step->info_after = sceKernelGetProcessTimeWide();
    step->base = sceKernelGetTimerBaseWide(timer);
    step->time = sceKernelGetTimerTimeWide(timer);
}

static int sum_between(const Step *step) {
    const SceUInt64 sum = step->info.baseTime + step->info.currentTime;
    return sum >= step->info_before && sum <= step->info_after;
}

int main(void) {
    const SceUID timer = sceKernelCreateTimer("info base", 0, NULL);
    Step started = { 0 };
    Step stopped = { 0 };
    Step set = { 0 };
    Step again = { 0 };

    const SceUInt64 start_before = sceKernelGetProcessTimeWide();
    started.result = sceKernelStartTimer(timer);
    const SceUInt64 start_after = sceKernelGetProcessTimeWide();
    read_step(timer, &started);

    sceKernelDelayThread(300000);
    stopped.result = sceKernelStopTimer(timer);
    read_step(timer, &stopped);

    const SceUInt64 set_previous = sceKernelSetTimerTimeWide(timer, SET_US);
    read_step(timer, &set);

    const SceUInt64 again_before = sceKernelGetProcessTimeWide();
    again.result = sceKernelStartTimer(timer);
    const SceUInt64 again_after = sceKernelGetProcessTimeWide();
    read_step(timer, &again);
    sceKernelStopTimer(timer);

    PRINT("started: the result", started.result);
    PRINT("started: the info base time is the timer's base", started.info.baseTime == started.base);
    PRINT("started: the base lies between the process time reads around the start",
          started.base >= start_before && started.base <= start_after);
    PRINT("started: the info base time plus current time lies between the process time reads",
          sum_between(&started));

    PRINT("stopped after 300 ms: the result", stopped.result);
    PRINT("stopped: the info base time is the count", stopped.info.baseTime == stopped.time);
    PRINT("stopped: the info current time is the count", stopped.info.currentTime == stopped.time);
    PRINT("stopped: the base reads 0", stopped.base == 0);
    PRINT("stopped: the count is at least 300 ms", stopped.time >= 300000);
    PRINT("stopped: the count is under 550 ms", stopped.time < 550000);

    PRINT("set to 5 s while stopped: the call gives back the count", set_previous == stopped.time);
    PRINT("set: the info base time is 5 s", set.info.baseTime == SET_US);
    PRINT("set: the info current time is 5 s", set.info.currentTime == SET_US);
    PRINT("set: the base reads 0", set.base == 0);

    PRINT("started again: the result", again.result);
    PRINT("started again: the info base time is the timer's base", again.info.baseTime == again.base);
    PRINT("started again: the base plus 5 s lies between the process time reads around the start",
          again.base + SET_US >= again_before && again.base + SET_US <= again_after);
    PRINT("started again: the info base time plus current time lies between the process time reads",
          sum_between(&again));
    PRINT("started again: the info current time is at least 5 s", again.info.currentTime >= SET_US);
    PRINT("started again: the info current time is under 5.25 s", again.info.currentTime < SET_US + 250000);

    sceKernelDeleteTimer(timer);
    test_exit();
    return 0;
}
