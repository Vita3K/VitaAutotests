// The timer calls _sceKernelGetTimerTime, _sceKernelGetTimerBase, _sceKernelGetTimerEventRemainingTime
// and _sceKernelCancelTimer (the count of waiting threads), called directly, and what they write to
// their output. The output is 8 bytes for the first three and 4 for the cancel. Before each call the
// output is set to 0xA5 bytes. A timer is in one of these states: stopped without an event, stopped
// with an event of 100 seconds, started without an event, started with an event of 100 seconds,
// started and then stopped, deleted, and U, a UID that isn't an object. Values are printed as
// comparisons: whether the output is still all 0xA5, whether it is zero, and for the time and the
// remaining time whether it is below a bound. Every case has a new timer. The parts, in this order:
// - each call on each of the 7 states, with room for the output: the result and what the output
//   holds after
// - each call on a stopped timer with an event, a deleted timer and U, whose values are known so no
//   byte of them can match the fill, with the output at the end of a memory block with no page
//   mapped after it (as in out_past_block_values, common/block_past_end.h), with room for all of it,
//   with 6 and 2 bytes before the end for the 8 byte outputs and 2 bytes before the end for the
//   count: the result and a mask of the bytes changed from the pointer on, bit n for byte n
// - each call with a NULL output on a stopped timer, a started timer, a deleted timer and U
// The cancel of a stopped timer with an event is left out everywhere, it stops the run.
// The app itself never touches the addresses after the block.
//
// On a PS Vita TV on firmware 3.65 every call writes its output, also when it fails, so a deleted
// timer and U give 0x80028241 and an output of 0. A stopped timer has a base of 0, and a timer with no
// event gives 0x80028242 for the remaining time with an output of 0. An output that runs past the end
// of the block gets its mapped bytes and the call gives 0x80022005, also for a deleted timer and U. A
// NULL output gives 0x80028241 for a deleted timer and U and 0x80020006 for a timer. Cancelling a
// stopped timer that has an event stopped the run there and lost its output.

#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "block_past_end.h"
#include "syscalls.h"
#include "test.h"
#include "threadmgr_extra.h"

#define UNKNOWN_UID 0x12345
#define MARKER 0xA5
#define EVENT_INTERVAL 100000000ULL
#define TIME_BOUND 60000000ULL
#define REMAINING_BOUND 101000000ULL
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

enum Call {
    TIME,
    BASE,
    REMAINING,
    CANCEL,
    CALLS,
};

enum State {
    STOPPED,
    STOPPED_EVENT,
    STARTED,
    STARTED_EVENT,
    RUN_STOPPED,
    DELETED,
    UNKNOWN,
    STATES,
};

static const char *const call_names[CALLS] = {
    "get the time", "get the base", "get the remaining time", "cancel",
};

static const char *const state_names[STATES] = {
    "a stopped timer", "a stopped timer with an event", "a started timer", "a started timer with an event",
    "a timer that ran and stopped", "a deleted timer", "U",
};

static unsigned int output_size(enum Call c) {
    return c == CANCEL ? 4 : 8;
}

static SceInt32 call(enum Call c, SceUID uid, void *out) {
    switch (c) {
    case TIME: return syscall_get_timer_time(uid, out);
    case BASE: return syscall_get_timer_base(uid, out);
    case REMAINING: return syscall_get_timer_event_remaining_time(uid, out);
    case CANCEL: return syscall_cancel_timer(uid, out);
    default: return -1;
    }
}

// Makes a timer in the state. A started timer has run for a moment, so its time isn't 0
static SceUID make_timer(enum State state) {
    const SceUID timer = sceKernelCreateTimer("outputs", 0, NULL);
    if (state == DELETED)
        sceKernelDeleteTimer(timer);
    if (state == UNKNOWN)
        return UNKNOWN_UID;
    if (state == STOPPED_EVENT || state == STARTED_EVENT) {
        SceUInt64 interval = EVENT_INTERVAL;
        sceKernelSetTimerEvent(timer, TIMER_TYPE_SET_EVENT, &interval, 0);
    }
    if (state == STARTED || state == STARTED_EVENT || state == RUN_STOPPED) {
        sceKernelStartTimer(timer);
        TEST_WAIT_FOR(sceKernelGetTimerTimeWide(timer) != 0);
    }
    if (state == RUN_STOPPED)
        sceKernelStopTimer(timer);
    return timer;
}

static void fill(void *out, unsigned int len) {
    for (unsigned int i = 0; i < len; i++)
        ((unsigned char *)out)[i] = MARKER;
}

static SceUInt64 value_of(const void *out, unsigned int len) {
    SceUInt64 value = 0;
    for (unsigned int i = 0; i < len; i++)
        value |= (SceUInt64)((const unsigned char *)out)[i] << (8 * i);
    return value;
}

// One call on a state with room for the output
static void run_in_place(enum Call c, enum State state) {
    if (c == CANCEL && state == STOPPED_EVENT)
        return;
    SceUInt64 out = 0;
    const unsigned int len = output_size(c);
    const SceUID timer = make_timer(state);
    fill(&out, 8);
    const SceInt32 result = call(c, timer, &out);
    PRINTF(result, "%s of %s", call_names[c], state_names[state]);
    PRINTF(past_end_changed_count(&out, len, MARKER) == 0, "%s of %s: the output is untouched", call_names[c], state_names[state]);
    PRINTF(value_of(&out, len) == 0, "%s of %s: the output is 0", call_names[c], state_names[state]);
    if (c == TIME)
        PRINTF(value_of(&out, len) < TIME_BOUND, "%s of %s: the output is below the bound", call_names[c], state_names[state]);
    if (c == REMAINING)
        PRINTF(value_of(&out, len) < REMAINING_BOUND, "%s of %s: the output is below the bound", call_names[c], state_names[state]);
    sceKernelDeleteTimer(timer);
}

static const enum State block_states[] = { STOPPED_EVENT, DELETED, UNKNOWN };
static const unsigned int block_backs[] = { 0, 6, 2 };

// The timers of the cases at the end of the block, made before it. An entry is 0 for U and a deleted timer
static SceUID block_timers[CALLS][COUNT(block_states)][COUNT(block_backs)];
static SceUID null_timers[CALLS][2];

static void run_at_end(enum Call c, unsigned int state_index, unsigned int back_index) {
    const enum State state = block_states[state_index];
    const unsigned int len = output_size(c);
    // The 4 byte count has 2 bytes before the end only, and the 8 byte outputs 6 and 2
    unsigned int back = block_backs[back_index] ? block_backs[back_index] : len;
    if (c == CANCEL && (back == 6 || state == STOPPED_EVENT))
        return;
    SceUID timer = block_timers[c][state_index][back_index];
    if (state == UNKNOWN)
        timer = UNKNOWN_UID;
    past_end_fill(MARKER);
    char *const out = past_end_end() - back;
    const SceInt32 result = call(c, timer, out);
    const char *const what = back == len ? "room for all of it" : (back == 6 ? "6 bytes before the end" : "2 bytes before the end");
    PRINTF(result, "%s of %s, %s", call_names[c], state_names[state], what);
    PRINTF(past_end_changed(out, back, MARKER), "%s of %s, %s: the bytes it changed", call_names[c], state_names[state], what);
}

int main(void) {
    for (unsigned int c = 0; c < CALLS; c++)
        for (unsigned int s = 0; s < STATES; s++)
            run_in_place(c, s);

    for (unsigned int c = 0; c < CALLS; c++) {
        for (unsigned int s = 0; s < COUNT(block_states); s++) {
            for (unsigned int b = 0; b < COUNT(block_backs); b++) {
                const enum State state = block_states[s];
                block_timers[c][s][b] = state == UNKNOWN ? UNKNOWN_UID : make_timer(state);
            }
        }
        null_timers[c][0] = make_timer(STOPPED);
        null_timers[c][1] = make_timer(STARTED);
    }

    const int found = past_end_open();
    if (found <= 0) {
        if (found == 0)
            test_skip_late("no block has 64 KiB in no block after it");
        else
            test_exit();
        return 0;
    }

    for (unsigned int c = 0; c < CALLS; c++)
        for (unsigned int s = 0; s < COUNT(block_states); s++)
            for (unsigned int b = 0; b < COUNT(block_backs); b++)
                run_at_end(c, s, b);
    past_end_close();

    // NULL outputs last
    static const enum State null_states[] = { STOPPED, STARTED, DELETED, UNKNOWN };
    for (unsigned int c = 0; c < CALLS; c++) {
        const SceUID deleted = make_timer(DELETED);
        const SceUID uids[] = { null_timers[c][0], null_timers[c][1], deleted, UNKNOWN_UID };
        for (unsigned int s = 0; s < COUNT(null_states); s++)
            PRINTF(call(c, uids[s], NULL), "%s of %s into a NULL pointer", call_names[c], state_names[null_states[s]]);
    }

    test_exit();
    return 0;
}
