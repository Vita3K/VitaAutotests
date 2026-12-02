// SetTimerEvent on a started timer that has an event armed, replacing it with an event of another
// type, interval or repeat setting. Each case runs on a fresh timer that is started before the
// replacement, and the main thread is the only thread of the test. The cases:
// - set to pulse: a started timer with a one shot set event of 5 s gets a one shot pulse event of
//   30 s. The info shows the new type, no repeat, the interval of 30 s and an active timer, and a
//   schedule between the timer's time before the set plus 30 s and its time after the set plus 30
//   s, so the schedule is counted from the call and not from the start or the old event.
// - repeat cleared: a started timer with a repeating set event of 5 s gets a one shot pulse event
//   of 30 s. The info shows the pulse type, no repeat and the interval of 30 s.
// - pulse to set: a manual reset timer with a repeating pulse event of 300 ms is started, and
//   after the first wait returns, a one shot set event of 300 ms replaces it. A wait with a 3 s
//   timeout returns 0 with the timer bit, and a poll right after it succeeds, since a set event
//   leaves the bit. After a clear of the bit, a wait with a 2 s timeout times out, since the
//   repeat is gone.
// - repeat to one shot: a manual reset timer with a repeating set event of 300 ms is started, and
//   after the first wait returns, a one shot set event of 1 s replaces it. The info shows no
//   repeat. A wait with a 3 s timeout returns 0, and after a clear of the bit, a wait with a 3 s
//   timeout times out, since the second fire doesn't come.
// - short to long: a timer with a one shot set event of 300 ms is started and replaced at once by
//   one of 5 s. A wait with a 1 s timeout times out, and a poll after it fails, so the old
//   schedule is gone.
// Times are only printed as comparisons, and each threshold is at least 250 ms from every outcome
// it tells apart.
//
// On a PS Vita TV on firmware 3.65 every replacement takes the new type, interval and repeat setting
// and keeps the timer running. The schedule is counted from the call. A set event leaves the bit after
// a wait and a pulse doesn't, a replaced repeat doesn't fire again, and the replaced short event of
// the last case never fires.

#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define SEC_US 1000000ULL

// Sets an event of the type, interval and repeat on the timer, and returns the call's result
static int set_event(SceUID timer, int type, SceUInt64 interval, int repeat) {
    SceUInt64 interval_us = interval;
    return sceKernelSetTimerEvent(timer, type, &interval_us, repeat);
}

// Waits for the timer's bit with a timeout, and returns the wait's result
static int wait_for_bit(SceUID timer, SceUInt32 timeout_us, SceUInt32 *bits) {
    SceUInt64 user_data = 0;
    SceUInt32 timeout = timeout_us;
    return sceKernelWaitEvent(timer, EVENT_TIMER, bits, &user_data, &timeout);
}

// Returns the timer's schedule, the count at which its event fires next
static SceUInt64 schedule_of(SceUID timer) {
    TimerInfo info = { .size = sizeof(info) };
    sceKernelGetTimerInfo(timer, &info);
    return info.schedule;
}

// Polls the timer's bit, and returns the call's result
static int poll_bit(SceUID timer) {
    SceUInt32 bits = 0;
    SceUInt64 user_data = 0;
    return sceKernelPollEvent(timer, EVENT_TIMER, &bits, &user_data);
}

// A one shot set event of 5 s is replaced by a one shot pulse event of 30 s on a started timer
static void set_to_pulse_case(void) {
    const SceUID timer = sceKernelCreateTimer("retype", EVENT_ATTR_MANUAL_RESET, NULL);
    const int first = set_event(timer, TIMER_TYPE_SET_EVENT, 5 * SEC_US, 0);
    const int started = sceKernelStartTimer(timer);
    const SceUInt64 before = sceKernelGetTimerTimeWide(timer);
    const int replaced = set_event(timer, TIMER_TYPE_PULSE_EVENT, 30 * SEC_US, 0);
    const SceUInt64 after = sceKernelGetTimerTimeWide(timer);
    TimerInfo info = { .size = sizeof(info) };
    const int info_result = sceKernelGetTimerInfo(timer, &info);
    PRINT("set to pulse: the set of a one shot set event of 5 s", first);
    PRINT("set to pulse: start", started);
    PRINT("set to pulse: the set of a one shot pulse event of 30 s", replaced);
    PRINT("set to pulse: the info call", info_result);
    PRINT("set to pulse: the info type", info.type);
    PRINT("set to pulse: the info repeat setting", info.repeat);
    PRINT("set to pulse: the info interval is 30 s", info.interval == 30 * SEC_US);
    PRINT("set to pulse: the info says the timer is active", info.active != 0);
    PRINT("set to pulse: the schedule is at least the time before the set plus 30 s",
          info.schedule >= before + 30 * SEC_US);
    PRINT("set to pulse: the schedule is at most the time after the set plus 30 s",
          info.schedule <= after + 30 * SEC_US);
    sceKernelStopTimer(timer);
    sceKernelDeleteTimer(timer);
}

// A repeating set event of 5 s is replaced by a one shot pulse event of 30 s on a started timer
static void repeat_cleared_case(void) {
    const SceUID timer = sceKernelCreateTimer("retype", EVENT_ATTR_MANUAL_RESET, NULL);
    const int first = set_event(timer, TIMER_TYPE_SET_EVENT, 5 * SEC_US, 1);
    const int started = sceKernelStartTimer(timer);
    TimerInfo before = { .size = sizeof(before) };
    const int before_result = sceKernelGetTimerInfo(timer, &before);
    const int replaced = set_event(timer, TIMER_TYPE_PULSE_EVENT, 30 * SEC_US, 0);
    TimerInfo info = { .size = sizeof(info) };
    const int info_result = sceKernelGetTimerInfo(timer, &info);
    PRINT("repeat cleared: the set of a repeating set event of 5 s", first);
    PRINT("repeat cleared: start", started);
    PRINT("repeat cleared: the info call before", before_result);
    PRINT("repeat cleared: the info repeat setting before", before.repeat);
    PRINT("repeat cleared: the set of a one shot pulse event of 30 s", replaced);
    PRINT("repeat cleared: the info call", info_result);
    PRINT("repeat cleared: the info type", info.type);
    PRINT("repeat cleared: the info repeat setting", info.repeat);
    PRINT("repeat cleared: the info interval is 30 s", info.interval == 30 * SEC_US);
    sceKernelStopTimer(timer);
    sceKernelDeleteTimer(timer);
}

// A repeating pulse event of 300 ms is replaced by a one shot set event of 300 ms
static void pulse_to_set_case(void) {
    const SceUID timer = sceKernelCreateTimer("retype", EVENT_ATTR_MANUAL_RESET, NULL);
    const int first_set = set_event(timer, TIMER_TYPE_PULSE_EVENT, 300000, 1);
    const int started = sceKernelStartTimer(timer);
    SceUInt32 bits = 0;
    const int first = wait_for_bit(timer, 3000000, &bits);
    // The schedule can move on a little after the wake, so wait until the repeat is armed again
    TEST_WAIT_FOR(schedule_of(timer) > 300000);
    const int replaced = set_event(timer, TIMER_TYPE_SET_EVENT, 300000, 0);
    bits = 0;
    const int second = wait_for_bit(timer, 3000000, &bits);
    const SceUInt32 second_bits = bits;
    const int poll = poll_bit(timer);
    const int cleared = sceKernelClearEvent(timer, 0);
    const int third = wait_for_bit(timer, 2000000, &bits);
    PRINT("pulse to set: the set of a repeating pulse event of 300 ms", first_set);
    PRINT("pulse to set: start", started);
    PRINT("pulse to set: the first wait with a 3 s timeout", first);
    PRINT("pulse to set: the set of a one shot set event of 300 ms", replaced);
    PRINT("pulse to set: the second wait with a 3 s timeout", second);
    PRINT("pulse to set: the second wait's bits", second_bits);
    PRINT("pulse to set: a poll right after the second wait", poll);
    PRINT("pulse to set: the clear", cleared);
    PRINT("pulse to set: the third wait with a 2 s timeout", third);
    sceKernelStopTimer(timer);
    sceKernelDeleteTimer(timer);
}

// A repeating set event of 300 ms is replaced by a one shot set event of 1 s
static void repeat_to_one_shot_case(void) {
    const SceUID timer = sceKernelCreateTimer("retype", EVENT_ATTR_MANUAL_RESET, NULL);
    const int first_set = set_event(timer, TIMER_TYPE_SET_EVENT, 300000, 1);
    const int started = sceKernelStartTimer(timer);
    SceUInt32 bits = 0;
    const int first = wait_for_bit(timer, 3000000, &bits);
    // The schedule can move on a little after the wake, so wait until the repeat is armed again
    TEST_WAIT_FOR(schedule_of(timer) > 300000);
    const int replaced = set_event(timer, TIMER_TYPE_SET_EVENT, 1 * SEC_US, 0);
    TimerInfo info = { .size = sizeof(info) };
    const int info_result = sceKernelGetTimerInfo(timer, &info);
    // The bit of the first fire is still set, so clear it before the wait for the one shot event
    const int cleared_first = sceKernelClearEvent(timer, 0);
    const SceUInt64 set = sceKernelGetProcessTimeWide();
    const int second = wait_for_bit(timer, 3000000, &bits);
    const SceUInt64 elapsed = sceKernelGetProcessTimeWide() - set;
    const int cleared = sceKernelClearEvent(timer, 0);
    const int third = wait_for_bit(timer, 3000000, &bits);
    PRINT("repeat to one shot: the set of a repeating set event of 300 ms", first_set);
    PRINT("repeat to one shot: start", started);
    PRINT("repeat to one shot: the first wait with a 3 s timeout", first);
    PRINT("repeat to one shot: the set of a one shot set event of 1 s", replaced);
    PRINT("repeat to one shot: the info call", info_result);
    PRINT("repeat to one shot: the info repeat setting", info.repeat);
    PRINT("repeat to one shot: the clear before the second wait", cleared_first);
    PRINT("repeat to one shot: the second wait with a 3 s timeout", second);
    PRINT("repeat to one shot: it returned over 700 ms after the set", elapsed > 700000);
    PRINT("repeat to one shot: it returned under 2 s after the set", elapsed < 2000000);
    PRINT("repeat to one shot: the clear after the second wait", cleared);
    PRINT("repeat to one shot: the third wait with a 3 s timeout", third);
    sceKernelStopTimer(timer);
    sceKernelDeleteTimer(timer);
}

// A one shot set event of 300 ms is replaced at once by one of 5 s
static void short_to_long_case(void) {
    const SceUID timer = sceKernelCreateTimer("retype", EVENT_ATTR_MANUAL_RESET, NULL);
    const int first_set = set_event(timer, TIMER_TYPE_SET_EVENT, 300000, 0);
    const int started = sceKernelStartTimer(timer);
    // Printed after the wait, since a print here would run into the old event's time
    const int replaced = set_event(timer, TIMER_TYPE_SET_EVENT, 5 * SEC_US, 0);
    SceUInt32 bits = 0;
    const int wait = wait_for_bit(timer, 1000000, &bits);
    const int poll = poll_bit(timer);
    PRINT("short to long: the set of a one shot set event of 300 ms", first_set);
    PRINT("short to long: start", started);
    PRINT("short to long: the set of a one shot set event of 5 s", replaced);
    PRINT("short to long: the wait with a 1 s timeout", wait);
    PRINT("short to long: a poll right after the wait", poll);
    sceKernelStopTimer(timer);
    sceKernelDeleteTimer(timer);
}

int main(void) {
    set_to_pulse_case();
    repeat_cleared_case();
    pulse_to_set_case();
    repeat_to_one_shot_case();
    short_to_long_case();

    test_exit();
    return 0;
}
