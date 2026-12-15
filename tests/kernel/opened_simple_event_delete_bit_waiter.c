// The wait on a simple event through an opened UID, while the event's creating UID is deleted
// during the wait. A waiter thread waits for the delete bit 0x8 through the opened UID, with a
// timeout of 2 seconds. The main thread waits until the event info counts the waiter, then deletes
// the creating UID and joins the thread. The cases:
// - the create of the openable event and the open of it through its name
// - the delete: its result
// - the wait: its result, the bits it got, whether the high word of its user data is the deleting
//   thread's UID and whether the low word is the process ID
// - the pattern and the info call through the opened UID after the delete
// - the close of the opened UID, the last UID of the event
//
// On a PS Vita TV on firmware 3.65 the create and open, the delete, the wait, and the pattern,
// info and close calls through the opened UID all return 0. The wait gets the delete bit 0x8.
// Both checks on its user data print 0x00000001, so the high word is the deleting thread's UID
// and the low word is the process ID. The pattern read after the delete is 0x10C, which includes
// the delete bit.
#include "test.h"
#include "threadmgr_extra.h"

#define NOT_DONE 0xDEAD

static SceUID opened;
static volatile int result_a = NOT_DONE;
static volatile SceUInt32 bits_a = NOT_DONE;
static volatile SceUInt64 user_data_a = NOT_DONE;

// Waits for the delete bit through the opened UID
static int waiter_delete_bit(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = TEST_WAIT_US;
    SceUInt32 got = NOT_DONE;
    SceUInt64 data = NOT_DONE;
    result_a = sceKernelWaitEvent(opened, EVENT_DELETE, &got, &data, &timeout);
    bits_a = got;
    user_data_a = data;
    return 0;
}

// Returns the number of threads waiting on the event, or -1 when its info call fails
static int event_waiters(SceUID event) {
    EventInfo info = { .size = sizeof(info) };
    return sceKernelGetEventInfo(event, &info) < 0 ? -1 : (int)info.numWaitThreads;
}

int main(void) {
    const SceUID self = sceKernelGetThreadId();
    const SceUID process = sceKernelGetProcessId();
    const SceUID creating = sceKernelCreateSimpleEvent("Opened delete bit", SCE_KERNEL_ATTR_OPENABLE, 0, NULL);
    opened = sceKernelOpenSimpleEvent("Opened delete bit");
    PRINT("create the openable simple event and open it", creating < 0 ? creating : test_created(opened));

    const SceUID thread = test_start_thread(waiter_delete_bit);
    TEST_WAIT_FOR(event_waiters(creating) == 1);

    PRINT("delete the creating UID", sceKernelDeleteSimpleEvent(creating));
    test_join_thread(thread);

    PRINT("the wait for the delete bit: its result", result_a);
    PRINT("the wait for the delete bit: the bits it got", bits_a);
    PRINT("the wait for the delete bit: the high word of its user data is the deleting thread's UID",
        (SceUInt32)(user_data_a >> 32) == (SceUInt32)self);
    PRINT("the wait for the delete bit: the low word of its user data is the process ID",
        (SceUInt32)user_data_a == (SceUInt32)process);

    SceUInt32 pattern = 0;
    PRINT("the pattern through the opened UID after the delete", sceKernelGetEventPattern(opened, &pattern));
    PRINT("the pattern bits after the delete", pattern);

    EventInfo info = { .size = sizeof(info) };
    PRINT("the info call through the opened UID after the delete", sceKernelGetEventInfo(opened, &info));
    PRINT("close the opened UID, the last", sceKernelCloseSimpleEvent(opened));
    test_exit();
    return 0;
}
