// Single value out pointers that start inside a memory block and run past its end into memory that
// isn't mapped, at other distances than out_past_block_end, and the calls that fail but write
// their value anyway. The block is found as in out_past_block_end (common/block_past_end.h). Before
// each case the test sets the last 0x100 bytes of the block to 0xA5, calls and prints the result
// and a mask of the bytes the call changed from the pointer on: bit n for byte n. Every object a
// case needs is made before the blocks. The cases, in this order:
// - a thread's exit status of 0x1234 (4 bytes) 3 bytes before the end, 1 byte before it, and with
//   room for all 4
// - a stopped timer's time, set to 0x0807060504030201 (8 bytes), 6 bytes before the end, 2 bytes
//   before it, and with room for all 8
// - the bits of a poll of an event flag that doesn't match, which fails with 0x800280E3, with room
//   for the 4 bytes and 2 bytes before the end
// - the count of a cancel of a deleted semaphore, which fails with 0x80028101, with room for the 4
//   bytes and 2 bytes before the end
// The app itself never touches the addresses after the block.
//
// On a PS Vita TV on firmware 3.65 a value that runs past the end fails with 0x80022005
// (INVALID_MEMORY_ACCESS) and the bytes before the end are written, so the exit status changes the
// first byte at 1 byte before the end and 3 bytes at 3 bytes before it (masks 0x1 and 0x7), the
// timer's time changes 6 and 2 bytes (masks 0x3F and 0x3), the same as a word at a time from the
// pointer up. With room for the value they are written whole and the call returns 0. The poll and
// the cancel copy their value out also when they fail, so with room for it they write 0 and return
// their own error, and 2 bytes before the end they write 2 bytes (mask 0x3) and return 0x80022005
// instead of their error.
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "block_past_end.h"
#include "test.h"
#include "threadmgr_extra.h"

#define MARKER 0xA5
#define TIME 0x0807060504030201ULL
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

enum Call {
    EXIT_STATUS,
    TIMER_TIME,
    POLL_MISS,
    CANCEL_DELETED,
};

typedef struct Case {
    const char *name;
    enum Call call;
    // How many bytes before the end of the block the pointer is
    unsigned int back;
} Case;

static const Case cases[] = {
    { "exit status, all of it fits", EXIT_STATUS, 4 },
    { "exit status, 3 bytes before the end", EXIT_STATUS, 3 },
    { "exit status, 1 byte before the end", EXIT_STATUS, 1 },
    { "timer time, all of it fits", TIMER_TIME, 8 },
    { "timer time, 6 bytes before the end", TIMER_TIME, 6 },
    { "timer time, 2 bytes before the end", TIMER_TIME, 2 },
    { "poll that misses, all of it fits", POLL_MISS, 4 },
    { "poll that misses, 2 bytes before the end", POLL_MISS, 2 },
    { "cancel of a deleted semaphore, all of it fits", CANCEL_DELETED, 4 },
    { "cancel of a deleted semaphore, 2 bytes before the end", CANCEL_DELETED, 2 },
};

static SceUID timer, ended, flag, deleted_sema;

static int ends(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0x1234;
}

static int call(enum Call c, void *out) {
    switch (c) {
    case EXIT_STATUS: return sceKernelGetThreadExitStatus(ended, out);
    case TIMER_TIME: return sceKernelGetTimerTime(timer, out);
    case POLL_MISS: return sceKernelPollEventFlag(flag, 0x1, SCE_EVENT_WAITOR, out);
    case CANCEL_DELETED: return sceKernelCancelSema(deleted_sema, 3, out);
    }
    return -1;
}

static void run_case(const Case *test) {
    past_end_fill(MARKER);
    char *const out = past_end_end() - test->back;
    const int result = call(test->call, out);
    PRINTF(result, "%s", test->name);
    PRINTF(past_end_changed(out, test->back, MARKER), "%s: the bytes it changed", test->name);
}

static void make_objects(void) {
    timer = sceKernelCreateTimer("past end", 0, NULL);
    sceKernelStartTimer(timer);
    sceKernelStopTimer(timer);
    SceKernelSysClock time = TIME;
    sceKernelSetTimerTime(timer, &time);
    ended = test_start_thread(ends);
    sceKernelWaitThreadEnd(ended, NULL, NULL);
    flag = sceKernelCreateEventFlag("past end", 0, 0, NULL);
    deleted_sema = sceKernelCreateSema("past end deleted", 0, 0, 5, NULL);
    sceKernelDeleteSema(deleted_sema);
}

static void delete_objects(void) {
    sceKernelDeleteEventFlag(flag);
    sceKernelDeleteThread(ended);
    sceKernelDeleteTimer(timer);
}

int main(void) {
    make_objects();
    const int found = past_end_open();
    if (found <= 0) {
        delete_objects();
        if (found == 0)
            test_skip("no block has 64 KiB in no block after it");
        else
            test_exit();
        return 0;
    }

    for (unsigned int i = 0; i < COUNT(cases); i++)
        run_case(&cases[i]);

    past_end_close();
    delete_objects();
    test_exit();
    return 0;
}
