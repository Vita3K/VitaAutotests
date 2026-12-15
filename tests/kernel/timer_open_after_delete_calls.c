// What a UID opened from an openable timer's name does once the creating UID is deleted, and what
// a callback registered through the creating UID gets from the open and the close of the new UID.
// The timer is created, a recording callback is registered through its creating UID, and the timer
// is opened by name as the first opened UID. Then the creating UID is deleted, the name is opened
// again as the second opened UID, and the calls through that UID are checked. The cases:
// - the open of the name after the delete, then a check: the callback's notifications, its runs
//   and the argument it got.
// - through the second opened UID, the info call with whether the info's attribute has the
//   openable bit, the time call, and a start, each with its result. A stop follows the start only
//   when the start gave 0.
// - the second opened UID closed, then a check with the same prints, and the close's result.
// - the first opened UID closed, the close's result, then the name opened once more, with the
//   open's result and the result of closing that UID.
// Each check prints the callback's notifications, its runs and the argument it got. The argument
// is set to 0xDEAD before each check runs the callback.
//
// On a PS Vita TV on firmware 3.65 the callback's notifications read 2 after the delete of the
// creating UID, and still 2 after the name opens again, which gives 0. The check after that open
// runs the callback once, and the argument it got is 0x8.
// Every call through the second opened UID fails with 0x80028241 (UNKNOWN_TIMER_ID): the info
// call, the time call, the start and the close. The openable bit check prints 0 after the failed
// info call, and no stop line is printed because the start failed.
// After the close of the second opened UID the notifications read 0, the callback runs 0 times,
// and the argument stays 0xDEAD.
// The close of the first opened UID also fails with 0x80028241, and so does the close of the UID
// from the name opened once more. That open gives 0. The other create, register, open and delete
// calls all give 0.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define NAME "Open after delete"

static volatile int calls, got_arg;

static int recording_callback(int notify_id, int count, int arg, void *common) {
    (void)notify_id;
    (void)count;
    (void)common;
    calls++;
    got_arg = arg;
    return 0;
}

// Prints the callback's notifications, runs it, and prints the runs and the argument it got
static void check(const char *name, SceUID cb) {
    calls = 0;
    got_arg = 0xDEAD;
    PRINTF(sceKernelGetCallbackCount(cb), "%s: the callback's notifications", name);
    sceKernelCheckCallback();
    PRINTF(calls, "%s: runs of the callback", name);
    PRINTF(got_arg, "%s: the argument it got", name);
}

// Prints the result of the info call through uid, and whether the info's attribute has the bit
// of an openable object
static void info_check(const char *name, SceUID uid) {
    TimerInfo info = { .size = sizeof(info) };
    PRINTF(sceKernelGetTimerInfo(uid, &info), "%s: the info call", name);
    PRINTF((info.attr & SCE_KERNEL_ATTR_OPENABLE) != 0, "%s: the info has the openable bit", name);
}

int main(void) {
    const SceUID cb = sceKernelCreateCallback("record", 0, recording_callback, NULL);
    const SceUID creating = sceKernelCreateTimer(NAME, SCE_KERNEL_ATTR_OPENABLE, NULL);
    PRINT("create the callback", test_created(cb));
    PRINT("create the timer", test_created(creating));
    PRINT("register the callback through the creating UID",
          sceKernelRegisterCallbackToEvent(creating, cb));

    const SceUID first = sceKernelOpenTimer(NAME);
    PRINT("open the timer by name as the first opened UID", test_created(first));
    PRINT("delete the creating UID", sceKernelDeleteTimer(creating));
    PRINTF(sceKernelGetCallbackCount(cb), "after the delete: the callback's notifications");

    // The open of the name after the delete, which is the case this test is about
    const SceUID second = sceKernelOpenTimer(NAME);
    PRINT("open the name again as the second opened UID", test_created(second));
    check("after the open of the name again", cb);

    info_check("through the second opened UID", second);
    SceKernelSysClock clock = { 0 };
    PRINT("the time through the second opened UID",
          sceKernelGetTimerTime(second, &clock));
    const int started = sceKernelStartTimer(second);
    PRINT("start through the second opened UID", started);
    if (started == 0)
        PRINT("stop through the second opened UID", sceKernelStopTimer(second));

    PRINT("close the second opened UID", sceKernelCloseTimer(second));
    check("after the close of the second opened UID", cb);

    PRINT("close the first opened UID", sceKernelCloseTimer(first));
    const SceUID third = sceKernelOpenTimer(NAME);
    PRINT("open the name once more", test_created(third));
    PRINT("close the UID of that open", sceKernelCloseTimer(third));

    PRINT("delete the callback", sceKernelDeleteCallback(cb));
    test_exit();
    return 0;
}
