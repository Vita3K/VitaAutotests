// Waits through an opened UID of a timer while the timer's creating UID is deleted.
// Thread A waits for the delete bit 0x8 through the opened UID, and thread B waits for the timer
// bit 0x8000 through the same opened UID, with a timeout of 8 s and 1 s. The main thread waits
// until each one is queued, reading the number of waiters the timer info counts, then deletes the
// creating UID and joins both threads. The cases:
// - the create and open of the timer, and the delete of the creating UID
// - the wait of A: its result, the bits it got, and whether the high word of its user data is
//   the deleting thread's UID and the low word the process ID
// - the wait of B: its result
// - the info call and the close through the opened UID after the delete
//
// On a PS Vita TV on firmware 3.65 the create and open check and the delete of the creating UID
// both print 0x00000000. The wait through the opened UID for the delete bit prints 0x00000000
// with the bits 0x00000008. Both checks on its user data print 0x00000001. The high word is the
// deleting thread's UID and the low word is the process ID. The wait through the opened UID for
// the timer bit prints 0x80028005 (WAIT_TIMEOUT). After the delete, the info call and the close
// through the opened UID both print 0x80028241 (UNKNOWN_TIMER_ID).
#include "test.h"
#include "threadmgr_extra.h"

#define NOT_DONE 0xDEAD

static SceUID opened;
static volatile int result_a = NOT_DONE, result_b = NOT_DONE;
static volatile SceUInt32 bits_a = NOT_DONE;
static volatile SceUInt64 user_data_a = NOT_DONE;

// Waits for the delete bit through the opened UID
static int waiter_delete_bit(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = 4 * TEST_WAIT_US;
    SceUInt32 got = NOT_DONE;
    SceUInt64 data = NOT_DONE;
    result_a = sceKernelWaitEvent(opened, EVENT_DELETE, &got, &data, &timeout);
    bits_a = got;
    user_data_a = data;
    return 0;
}

// Waits for the timer bit through the opened UID
static int waiter_timer_bit(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = TEST_WAIT_US / 2;
    SceUInt32 got = NOT_DONE;
    SceUInt64 data = NOT_DONE;
    result_b = sceKernelWaitEvent(opened, EVENT_TIMER, &got, &data, &timeout);
    return 0;
}

// Returns the number of threads waiting on the timer, or -1 when its info call fails
static int timer_waiters(SceUID timer) {
    TimerInfo info = { .size = sizeof(info) };
    return sceKernelGetTimerInfo(timer, &info) < 0 ? -1 : (int)info.numWaitThreads;
}

int main(void) {
    const SceUID self = sceKernelGetThreadId();
    const SceUID process = sceKernelGetProcessId();
    const SceUID creating = sceKernelCreateTimer("Opened delete bit", SCE_KERNEL_ATTR_OPENABLE, NULL);
    opened = sceKernelOpenTimer("Opened delete bit");
    PRINT("create the openable timer and open it", creating < 0 ? creating : test_created(opened));

    const SceUID thread_a = test_start_thread(waiter_delete_bit);
    TEST_WAIT_FOR(timer_waiters(creating) == 1);
    const SceUID thread_b = test_start_thread(waiter_timer_bit);
    TEST_WAIT_FOR(timer_waiters(creating) == 2);

    PRINT("delete the creating UID", sceKernelDeleteTimer(creating));
    test_join_thread(thread_a);
    test_join_thread(thread_b);

    PRINT("the wait for the delete bit: its result", result_a);
    PRINT("the wait for the delete bit: the bits it got", bits_a);
    PRINT("the wait for the delete bit: the high word of its user data is the deleting thread's UID",
        (SceUInt32)(user_data_a >> 32) == (SceUInt32)self);
    PRINT("the wait for the delete bit: the low word of its user data is the process ID",
        (SceUInt32)user_data_a == (SceUInt32)process);
    PRINT("the wait for the timer bit: its result", result_b);

    TimerInfo info = { .size = sizeof(info) };
    PRINT("the info call through the opened UID after the delete", sceKernelGetTimerInfo(opened, &info));
    PRINT("close the opened UID after the delete", sceKernelCloseTimer(opened));
    test_exit();
    return 0;
}
