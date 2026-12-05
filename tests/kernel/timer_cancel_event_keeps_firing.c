// What the plain event cancel calls do to a timer through its UID, compared with
// sceKernelCancelTimer. Every case has a fresh timer with a one shot set event 800 ms ahead,
// started before the waiter. Every thread is pinned to core 0, the waiters at 0xB0 below the main
// thread at 0x60, so a waiter that a cancel woke can't run before the main thread blocks in a join.
// The main thread reads what it needs before it joins a waiter, and prints after the joins. The
// cases:
// - plain waiter: CancelEvent on an auto reset timer with a waiter. A second waiter that starts after
//   the cancel waits for the timer to fire.
// - multiple wait: CancelEvent on a multiple wait on a manual reset timer and a simple event. A
//   second multiple wait that starts after the cancel waits for the timer to fire.
// - set pattern: CancelEventWithSetPattern with the user bit A and user data 0x55 on a plain waiter
//   of a manual reset timer. Then the main thread waits for the timer to fire and reads the pattern
//   and the user data.
// - timer cancel: CancelTimer on a plain waiter of a manual reset timer. A second waiter that
//   starts after it waits for twice the original delay, and then the main thread polls the timer
//   and starts it again.
//
// On a PS Vita TV on firmware 3.65 sceKernelCancelEvent and sceKernelCancelEventWithSetPattern
// end the waits on the timer, a multiple wait's entry too, with 0x80028007, bits 0x10 and user data
// 0, and count one each. The timer stays active and its event still comes: a waiter that starts
// after the cancel gets bit 0x8000. The cancel with a set pattern leaves bit A and the user data
// 0x55, and the fire then adds the timer bit and sets the user data to 0. sceKernelCancelTimer also
// ends the waiter and leaves the timer active, but a waiter after it times out, and a start of the
// still running timer returns 1.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
#define NOT_DONE 0xDEAD
#define MULTI_EVENTS_WAIT_ID ((SceUID)0x80000000)

// The delay of the timer's one shot event
#define DELAY_US 800000

// A wait that stays queued still ends after this
#define WAIT_LIMIT (3 * TEST_WAIT_US)

// The user data of the cancel with a set pattern
#define CANCEL_USER_DATA 0x55

static SceUID timer;
static SceUID other_event;

// What the two waiters of a case get, by slot, and the timeout each one waits with
static SceUInt32 timeouts[2];
static volatile int returned[2];
static int wait_result[2];
static SceUInt32 wait_bits[2];
static SceUInt64 wait_user_data[2];
static ResultEvent multi_results[2][2];

// Waits for the timer bit with the timeout of its slot, and keeps what the wait returned
static int plain_waiter(SceSize args, void *argp) {
    (void)args;
    const int slot = *(const int *)argp;
    SceUInt32 timeout = timeouts[slot];
    SceUInt32 bits = NOT_DONE;
    SceUInt64 user_data = NOT_DONE;
    wait_result[slot] = sceKernelWaitEvent(timer, EVENT_TIMER, &bits, &user_data, &timeout);
    wait_bits[slot] = bits;
    wait_user_data[slot] = user_data;
    returned[slot] = 1;
    return 0;
}

// Waits with OR for the timer bit or bit A of the other event, and keeps what the wait returned
static int multi_waiter(SceSize args, void *argp) {
    (void)args;
    const int slot = *(const int *)argp;
    WaitEvent events[2] = { { timer, EVENT_TIMER }, { other_event, EVENT_BIT_A } };
    SceUInt32 timeout = timeouts[slot];
    wait_result[slot] = sceKernelWaitMultipleEvents(events, 2, EVENT_WAIT_MODE_OR, multi_results[slot], &timeout);
    returned[slot] = 1;
    return 0;
}

// Starts a waiter on core 0 in the slot, and returns once it is in its wait or has returned
static SceUID start_waiter(SceKernelThreadEntry entry, int slot, SceUInt32 timeout, int multi) {
    timeouts[slot] = timeout;
    returned[slot] = 0;
    wait_result[slot] = NOT_DONE;
    wait_bits[slot] = NOT_DONE;
    wait_user_data[slot] = NOT_DONE;
    sceClibMemset(multi_results[slot], 0xAA, sizeof(multi_results[slot]));
    const SceUID thread = sceKernelCreateThread("waiter", entry, WAITER_PRIORITY, 0x4000, 0,
                                                SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(thread, sizeof(slot), &slot);
    if (multi)
        TEST_WAIT_FOR(test_in_wait(thread, WAIT_TYPE_MP_EVENTS, MULTI_EVENTS_WAIT_ID) || returned[slot]);
    else
        TEST_WAIT_FOR(test_in_wait(thread, WAIT_TYPE_EVENT, timer) || returned[slot]);
    return thread;
}

// Creates a timer with a one shot set event DELAY_US ahead, and starts it
static void start_timer(const char *name, SceUInt32 attr) {
    SceUInt64 interval = DELAY_US;
    timer = sceKernelCreateTimer(name, attr, NULL);
    sceKernelSetTimerEvent(timer, TIMER_TYPE_SET_EVENT, &interval, 0);
    sceKernelStartTimer(timer);
}

// Returns whether the timer is active, as its info reports it
static SceInt32 timer_active(void) {
    TimerInfo info = { .size = sizeof(info), .active = NOT_DONE };
    sceKernelGetTimerInfo(timer, &info);
    return info.active;
}

// Returns the pattern of the timer, as its event info reports it
static SceUInt32 timer_pattern(void) {
    EventInfo info = { .size = sizeof(info), .eventPattern = NOT_DONE };
    sceKernelGetEventInfo(timer, &info);
    return info.eventPattern;
}

// Returns the user data of the timer, as its event info reports it
static SceUInt32 timer_user_data(void) {
    EventInfo info = { .size = sizeof(info), .userData = NOT_DONE };
    sceKernelGetEventInfo(timer, &info);
    return (SceUInt32)info.userData;
}

// Returns whether the object is the timer, 1 for it and 0 for anything else
static int is_timer(SceUID id) {
    return id == timer;
}

// Deletes the timer, stopping it first
static void delete_timer(void) {
    sceKernelStopTimer(timer);
    sceKernelDeleteTimer(timer);
}

// A cancel of a timer with a plain waiter, then a second waiter
static void plain_case(void) {
    start_timer("plain", EVENT_ATTR_AUTO_RESET);
    const SceUID first = start_waiter(plain_waiter, 0, WAIT_LIMIT, 0);
    SceUInt32 count = NOT_DONE;
    const int cancel = sceKernelCancelEvent(timer, &count);
    const SceUInt32 bit_after_cancel = timer_pattern() & EVENT_TIMER;
    const SceInt32 active_after_cancel = timer_active();
    test_join_thread(first);

    const SceUID second = start_waiter(plain_waiter, 1, WAIT_LIMIT, 0);
    test_join_thread(second);
    const SceUInt32 bit_after_second = timer_pattern() & EVENT_TIMER;

    PRINT("plain waiter: the cancel", cancel);
    PRINT("plain waiter: the count", count);
    PRINT("plain waiter: the first waiter's result", wait_result[0]);
    PRINT("plain waiter: the first waiter's bits", wait_bits[0]);
    PRINT("plain waiter: the first waiter's user data", (SceUInt32)wait_user_data[0]);
    PRINT("plain waiter: the timer bit after the cancel", bit_after_cancel);
    PRINT("plain waiter: the timer is active after the cancel", active_after_cancel);
    PRINT("plain waiter: the second waiter's result", wait_result[1]);
    PRINT("plain waiter: the second waiter's bits", wait_bits[1]);
    PRINT("plain waiter: the second waiter's user data", (SceUInt32)wait_user_data[1]);
    PRINT("plain waiter: the timer bit after the second waiter", bit_after_second);
    delete_timer();
}

// A cancel of a timer with a multiple wait, then a second multiple wait
static void multi_case(void) {
    start_timer("multi", EVENT_ATTR_MANUAL_RESET);
    other_event = sceKernelCreateSimpleEvent("other", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    const SceUID first = start_waiter(multi_waiter, 0, WAIT_LIMIT, 1);
    SceUInt32 count = NOT_DONE;
    const int cancel = sceKernelCancelEvent(timer, &count);
    const SceUInt32 bit_after_cancel = timer_pattern() & EVENT_TIMER;
    const SceInt32 active_after_cancel = timer_active();
    test_join_thread(first);

    const SceUID second = start_waiter(multi_waiter, 1, WAIT_LIMIT, 1);
    test_join_thread(second);

    PRINT("multiple wait: the cancel", cancel);
    PRINT("multiple wait: the count", count);
    PRINT("multiple wait: the first call", wait_result[0]);
    PRINT("multiple wait: the first entry 0 is the timer", is_timer(multi_results[0][0].eventId));
    PRINT("multiple wait: the first entry 0 result", multi_results[0][0].result);
    PRINT("multiple wait: the first entry 0 bits", multi_results[0][0].resultPattern);
    PRINT("multiple wait: the first entry 0 user data", (SceUInt32)multi_results[0][0].userData);
    PRINT("multiple wait: the timer bit after the cancel", bit_after_cancel);
    PRINT("multiple wait: the timer is active after the cancel", active_after_cancel);
    PRINT("multiple wait: the second call", wait_result[1]);
    PRINT("multiple wait: the second entry 0 is the timer", is_timer(multi_results[1][0].eventId));
    PRINT("multiple wait: the second entry 0 result", multi_results[1][0].result);
    PRINT("multiple wait: the second entry 0 bits", multi_results[1][0].resultPattern);
    PRINT("multiple wait: the second entry 0 user data", (SceUInt32)multi_results[1][0].userData);
    delete_timer();
    sceKernelDeleteSimpleEvent(other_event);
}

// A cancel with the user bit A and user data on a timer, then the timer's fire
static void set_pattern_case(void) {
    start_timer("pattern", EVENT_ATTR_MANUAL_RESET);
    const SceUID waiter = start_waiter(plain_waiter, 0, WAIT_LIMIT, 0);
    SceUInt32 count = NOT_DONE;
    const int cancel = sceKernelCancelEventWithSetPattern(timer, EVENT_BIT_A, CANCEL_USER_DATA, &count);
    const SceUInt32 pattern_after_cancel = timer_pattern();
    const SceUInt32 user_data_after_cancel = timer_user_data();
    const SceInt32 active_after_cancel = timer_active();
    test_join_thread(waiter);

    // A poll doesn't clear a manual reset bit, so it only reads the bit until the timer fires
    SceUInt32 poll_bits = NOT_DONE;
    SceUInt64 poll_user_data = NOT_DONE;
    TEST_WAIT_FOR(sceKernelPollEvent(timer, EVENT_TIMER, &poll_bits, &poll_user_data) == 0);
    const int poll = sceKernelPollEvent(timer, EVENT_TIMER | EVENT_BIT_A, &poll_bits, &poll_user_data);
    const SceUInt32 user_data_after_fire = timer_user_data();

    PRINT("set pattern: the cancel", cancel);
    PRINT("set pattern: the count", count);
    PRINT("set pattern: the waiter's result", wait_result[0]);
    PRINT("set pattern: the waiter's bits", wait_bits[0]);
    PRINT("set pattern: the timer bit after the cancel", pattern_after_cancel & EVENT_TIMER);
    PRINT("set pattern: bit A after the cancel", pattern_after_cancel & EVENT_BIT_A);
    PRINT("set pattern: the user data after the cancel", user_data_after_cancel);
    PRINT("set pattern: the timer is active after the cancel", active_after_cancel);
    PRINT("set pattern: the poll after the fire", poll);
    PRINT("set pattern: the poll's bits", poll_bits);
    PRINT("set pattern: the poll's user data", (SceUInt32)poll_user_data);
    PRINT("set pattern: the user data after the fire", user_data_after_fire);
    delete_timer();
}

// A timer cancel with a plain waiter, then a second waiter that waits twice the delay
static void timer_cancel_case(void) {
    start_timer("cancel", EVENT_ATTR_MANUAL_RESET);
    const SceUID first = start_waiter(plain_waiter, 0, WAIT_LIMIT, 0);
    SceUInt32 count = NOT_DONE;
    const int cancel = sceKernelCancelTimer(timer, &count);
    const SceInt32 active_after_cancel = timer_active();
    test_join_thread(first);

    const SceUID second = start_waiter(plain_waiter, 1, 2 * DELAY_US, 0);
    test_join_thread(second);
    const SceUInt32 bit_after_second = timer_pattern() & EVENT_TIMER;
    SceUInt32 poll_bits = NOT_DONE;
    SceUInt64 poll_user_data = NOT_DONE;
    const int poll = sceKernelPollEvent(timer, EVENT_TIMER, &poll_bits, &poll_user_data);
    const int start_again = sceKernelStartTimer(timer);

    PRINT("timer cancel: the cancel", cancel);
    PRINT("timer cancel: the count", count);
    PRINT("timer cancel: the first waiter's result", wait_result[0]);
    PRINT("timer cancel: the first waiter's bits", wait_bits[0]);
    PRINT("timer cancel: the timer is active after the cancel", active_after_cancel);
    PRINT("timer cancel: the second waiter's result", wait_result[1]);
    PRINT("timer cancel: the timer bit after the second waiter", bit_after_second);
    PRINT("timer cancel: the poll fails", poll < 0);
    PRINT("timer cancel: the start of a running timer", start_again);
    delete_timer();
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);

    plain_case();
    multi_case();
    set_pattern_case();
    timer_cancel_case();

    test_exit();
    return 0;
}
