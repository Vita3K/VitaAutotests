// A set with notification of a simple event E reaches the callbacks of three threads that registered
// them to E, T1 first. T1 waits with callbacks on a semaphore at 0. T2 waits with callbacks on an
// event flag. T3 waits without callbacks on a second semaphore at 0. Each thread creates its own
// callback, registers it to E, and waits with a timeout of 6 seconds. The main thread sends the
// notifications to E and reads what the threads and the objects show right after them, with no call
// that can block in between. Then it blocks until both callbacks of T1 and T2 ran and the two
// threads wait again, and reads the callbacks' arguments, the info of T3's callback and the
// objects again. Then it releases the three waits and joins the threads, so the prints come after
// every thread has ended. Every thread is pinned to core 0. The main thread runs at 0x60 and the
// threads at 0xB0, so a thread only runs while the main thread blocks. The cases:
// - one set with notification, with the argument 0x55
// - two sets with notification in a row, with the arguments 0x55 and 0x66, before the main thread
//   blocks, which shows the count and argument each callback gets
// Each case prints the registrations, the notify calls, then right after them the pending
// notifications of the three callbacks, the status and wait type of each thread and the waiting
// threads of the three objects. After the main thread blocked it prints the runs of each
// callback, whether its notify ID is the event, its count and argument, whether T1 and T2 wait
// again, the waiting threads of the objects, whether T3 still waits, and the notify ID, count and
// argument that the info of T3's callback reports. Last it prints the releases and the results of
// the three waits.
//
// On a PS Vita TV on firmware 3.65 one notifying set wakes T1 and T2, which run their callbacks once
// with the set's argument and wait again on their objects. T3, which waits without callbacks, keeps
// its notification pending and doesn't run it. After two notifies in a row each callback runs once
// with count 2 and the second argument.
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define WAITER_PRIORITY 0xB0
#define NOT_DONE 0xDEAD
#define LONG_US (3 * TEST_WAIT_US)

// What one thread and its callback record
typedef struct Owner {
    SceUID callback;
    volatile int runs, got_notify_id, got_count, got_arg;
    volatile int register_result, wait_result;
} Owner;

static SceUID event, sema1, flag, sema2;
static Owner owners[3];

// Records the arguments of the notification, which the callback gets when its thread runs it
static int notified_callback(int notify_id, int count, int arg, void *common) {
    Owner *owner = common;
    owner->runs++;
    owner->got_notify_id = notify_id;
    owner->got_count = count;
    owner->got_arg = arg;
    return 0;
}

// Creates the callback of owner and registers it to E
static void create_and_register(Owner *owner) {
    owner->callback = sceKernelCreateCallback("notified", 0, notified_callback, owner);
    owner->register_result = sceKernelRegisterCallbackToEvent(event, owner->callback);
}

// T1 waits with callbacks on the semaphore
static int waiter_sema(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    create_and_register(&owners[0]);
    SceUInt timeout = LONG_US;
    owners[0].wait_result = sceKernelWaitSemaCB(sema1, 1, &timeout);
    sceKernelDeleteCallback(owners[0].callback);
    return 0;
}

// T2 waits with callbacks on the event flag
static int waiter_flag(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    create_and_register(&owners[1]);
    SceUInt timeout = LONG_US;
    SceUInt32 bits = 0;
    owners[1].wait_result = sceKernelWaitEventFlagCB(flag, 0x1, SCE_EVENT_WAITOR, &bits, &timeout);
    sceKernelDeleteCallback(owners[1].callback);
    return 0;
}

// T3 waits without callbacks on the second semaphore
static int waiter_plain(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    create_and_register(&owners[2]);
    SceUInt timeout = LONG_US;
    owners[2].wait_result = sceKernelWaitSema(sema2, 1, &timeout);
    sceKernelDeleteCallback(owners[2].callback);
    return 0;
}

// Returns the status of thread, which is 2 when it is ready and 8 when it waits
static int status_of(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    return sceKernelGetThreadInfo(thread, &info) == 0 ? (int)info.status : NOT_DONE;
}

// Returns the wait type of thread, where the callback bit marks a wait with callbacks
static SceUInt32 wait_type_of(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    return sceKernelGetThreadInfo(thread, &info) == 0 ? info.waitType : NOT_DONE;
}

// Returns the number of threads waiting on a semaphore, or NOT_DONE if the call fails
static int sema_waiting(SceUID sema) {
    SceKernelSemaInfo info = { .size = sizeof(info) };
    return sceKernelGetSemaInfo(sema, &info) == 0 ? info.numWaitThreads : NOT_DONE;
}

// Returns the number of threads waiting on the event flag, or NOT_DONE if the call fails
static int flag_waiting(void) {
    SceKernelEventFlagInfo info = { .size = sizeof(info) };
    return sceKernelGetEventFlagInfo(flag, &info) == 0 ? info.numWaitThreads : NOT_DONE;
}

// Returns whether T1 and T2 ran their callbacks and wait again with callbacks
static int both_ran_and_wait(SceUID t1, SceUID t2) {
    return owners[0].runs > 0 && owners[1].runs > 0 && test_in_wait(t1, WAIT_TYPE_SEMA | WAIT_TYPE_CB, sema1) &&
           test_in_wait(t2, WAIT_TYPE_EVENT_FLAG | WAIT_TYPE_CB, flag);
}

// Blocks until both callbacks ran and their threads wait again, for at most 2 seconds on the
// process clock, so the release below comes before the 6 second deadline of the waits
static void wait_for_both(SceUID t1, SceUID t2) {
    const SceUInt64 end = sceKernelGetProcessTimeWide() + 2000000;
    while (!both_ran_and_wait(t1, t2) && sceKernelGetProcessTimeWide() < end)
        sceKernelDelayThread(1000);
}

// Runs one case with 1 or 2 sets with notification, whose arguments are 0x55 then 0x66
static void run_case(int notifies, const char *name) {
    event = sceKernelCreateSimpleEvent("event", EVENT_ATTR_NOTIFY_CB_ALL, 0, NULL);
    sema1 = sceKernelCreateSema("sema1", 0, 0, 1, NULL);
    flag = sceKernelCreateEventFlag("flag", 0, 0, NULL);
    sema2 = sceKernelCreateSema("sema2", 0, 0, 1, NULL);
    for (int i = 0; i < 3; i++)
        owners[i] = (Owner){ .got_notify_id = NOT_DONE, .got_count = NOT_DONE, .got_arg = NOT_DONE, .register_result = NOT_DONE, .wait_result = NOT_DONE };

    // The threads start one after the other, so their registrations on E are in this order
    const SceUID t1 = sceKernelCreateThread("t1", waiter_sema, WAITER_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(t1, 0, NULL);
    TEST_WAIT_FOR(test_in_wait(t1, WAIT_TYPE_SEMA | WAIT_TYPE_CB, sema1));
    const SceUID t2 = sceKernelCreateThread("t2", waiter_flag, WAITER_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(t2, 0, NULL);
    TEST_WAIT_FOR(test_in_wait(t2, WAIT_TYPE_EVENT_FLAG | WAIT_TYPE_CB, flag));
    const SceUID t3 = sceKernelCreateThread("t3", waiter_plain, WAITER_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(t3, 0, NULL);
    TEST_WAIT_FOR(test_in_wait(t3, WAIT_TYPE_SEMA, sema2));

    const int notify1 = sceKernelSetEventWithNotifyCallback(event, EVENT_BIT_A, 0, 0x55);
    const int notify2 = notifies > 1 ? sceKernelSetEventWithNotifyCallback(event, EVENT_BIT_B, 0, 0x66) : NOT_DONE;
    int pending[3], status[3];
    SceUInt32 wait_type[3];
    const SceUID threads[3] = { t1, t2, t3 };
    for (int i = 0; i < 3; i++) {
        pending[i] = sceKernelGetCallbackCount(owners[i].callback);
        status[i] = status_of(threads[i]);
        wait_type[i] = wait_type_of(threads[i]);
    }
    const int sema1_after_notify = sema_waiting(sema1);
    const int flag_after_notify = flag_waiting();
    const int sema2_after_notify = sema_waiting(sema2);

    wait_for_both(t1, t2);
    int ran[3], id_is_event[3], count[3], arg[3];
    for (int i = 0; i < 2; i++) {
        ran[i] = owners[i].runs;
        id_is_event[i] = owners[i].got_notify_id == event;
        count[i] = owners[i].got_count;
        arg[i] = owners[i].got_arg;
    }
    CallbackInfo info = { .size = sizeof(info) };
    const int info_result = sceKernelGetCallbackInfo(owners[2].callback, (SceKernelCallbackInfo *)&info);
    ran[2] = owners[2].runs;
    id_is_event[2] = info.notifyId == event;
    count[2] = info.notifyCount;
    arg[2] = info.notifyArg;
    const int t1_again = test_in_wait(t1, WAIT_TYPE_SEMA | WAIT_TYPE_CB, sema1);
    const int t2_again = test_in_wait(t2, WAIT_TYPE_EVENT_FLAG | WAIT_TYPE_CB, flag);
    const int t3_waits = test_in_wait(t3, WAIT_TYPE_SEMA, sema2);
    const int sema1_again = sema_waiting(sema1);
    const int flag_again = flag_waiting();
    const int sema2_again = sema_waiting(sema2);
    const int t3_pending_after = sceKernelGetCallbackCount(owners[2].callback);

    const int release1 = sceKernelSignalSema(sema1, 1);
    const int release2 = sceKernelSetEventFlag(flag, 0x1);
    const int release3 = sceKernelSignalSema(sema2, 1);
    test_join_thread(t1);
    test_join_thread(t2);
    test_join_thread(t3);
    sceKernelDeleteSema(sema1);
    sceKernelDeleteEventFlag(flag);
    sceKernelDeleteSema(sema2);
    sceKernelDeleteSimpleEvent(event);

    for (int i = 0; i < 3; i++)
        PRINTF(owners[i].register_result, "%s: T%d's registration of its callback to the event", name, i + 1);
    PRINTF(notify1, "%s: the first notify", name);
    if (notifies > 1)
        PRINTF(notify2, "%s: the second notify", name);
    for (int i = 0; i < 3; i++)
        PRINTF(pending[i], "%s: T%d's callback's notifications after the notifies", name, i + 1);
    for (int i = 0; i < 3; i++)
        PRINTF(status[i], "%s: T%d's status after the notifies", name, i + 1);
    for (int i = 0; i < 3; i++)
        PRINTF(wait_type[i], "%s: T%d's wait type after the notifies", name, i + 1);
    PRINTF(sema1_after_notify, "%s: the waiting threads of the first semaphore after the notifies", name);
    PRINTF(flag_after_notify, "%s: the waiting threads of the event flag after the notifies", name);
    PRINTF(sema2_after_notify, "%s: the waiting threads of the second semaphore after the notifies", name);
    for (int i = 0; i < 3; i++) {
        PRINTF(ran[i], "%s: runs of T%d's callback", name, i + 1);
        PRINTF(id_is_event[i], "%s: T%d's notify ID is the event", name, i + 1);
        PRINTF(count[i], "%s: T%d's count", name, i + 1);
        PRINTF(arg[i], "%s: T%d's argument", name, i + 1);
    }
    PRINTF(info_result, "%s: the info of T3's callback", name);
    PRINTF(t1_again, "%s: T1 waits again", name);
    PRINTF(t2_again, "%s: T2 waits again", name);
    PRINTF(t3_waits, "%s: T3 still waits", name);
    PRINTF(sema1_again, "%s: the waiting threads of the first semaphore after the runs", name);
    PRINTF(flag_again, "%s: the waiting threads of the event flag after the runs", name);
    PRINTF(sema2_again, "%s: the waiting threads of the second semaphore after the runs", name);
    PRINTF(t3_pending_after, "%s: T3's callback's notifications after the runs", name);
    PRINTF(release1, "%s: the release of T1", name);
    PRINTF(release2, "%s: the release of T2", name);
    PRINTF(release3, "%s: the release of T3", name);
    for (int i = 0; i < 3; i++)
        PRINTF(owners[i].wait_result, "%s: T%d's wait result", name, i + 1);
    PRINTF(owners[2].runs, "%s: runs of T3's callback at the end", name);
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);

    run_case(1, "one notify");
    run_case(2, "two notifies");

    test_exit();
    return 0;
}
