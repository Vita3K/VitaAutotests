// A callback registered to an openable simple event through an opened UID, with that opened UID
// closed while the creating UID stays open. The test opened_uid_reports covers the registration
// through the opened UID with the creating UID deleted first, and
// simple_event_open_close_notify_arg covers the registration through the creating UID. Here the
// callback is registered through the opened UID, that UID is closed, and a set with notification
// goes through the creating UID.
// The cases:
// - the registration through the opened UID.
// - a set with notification through the creating UID, then the callback's notifications and runs,
//   and the notify ID it got, 0 for the opened UID, 1 for the creating UID and 2 for anything else.
// - the close of the opened UID, then the same set and readouts through the creating UID.
// - the unregistration through the creating UID, then a second one.
// Last, the event and the callback are deleted.
//
// On a PS Vita TV on firmware 3.65 the create, open, register, set, close and delete calls all
// return 0, and so does the first unregister. The second unregister through the creating UID
// gives 0x800280A3 (CALLBACK_NOT_REGISTERED). Before the close, the callback's notification count
// reads 1 and the check runs the callback once, with the notify ID of the opened UID. After the
// close, the count reads 2 after a set through the creating UID, and the check still runs the
// callback only once, again with the notify ID of the opened UID.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

static volatile int calls, got_notify_id;

static int recording_callback(int notify_id, int count, int arg, void *common) {
    (void)count;
    (void)arg;
    (void)common;
    calls++;
    got_notify_id = notify_id;
    return 0;
}

// 0 for given, 1 for other, 2 for anything else
static int which(SceUID seen, SceUID given, SceUID other) {
    return seen == given ? 0 : seen == other ? 1 : 2;
}

// Prints the callback's notifications, runs it, and prints the notify ID it got
static void check(const char *name, SceUID cb, SceUID opened, SceUID event) {
    calls = 0;
    got_notify_id = 0xDEAD;
    PRINTF(sceKernelGetCallbackCount(cb), "%s: the callback's notifications", name);
    sceKernelCheckCallback();
    PRINTF(calls, "%s: runs of the callback", name);
    if (calls)
        PRINTF(which(got_notify_id, opened, event), "%s: the notify ID it got", name);
}

int main(void) {
    const SceUID cb = sceKernelCreateCallback("record", 0, recording_callback, NULL);
    const SceUID event =
        sceKernelCreateSimpleEvent("Opened stays", SCE_KERNEL_ATTR_OPENABLE, 0, NULL);
    const SceUID opened = sceKernelOpenSimpleEvent("Opened stays");
    PRINT("create the event", test_created(event));
    PRINT("open the event", test_created(opened));

    PRINT("register through the opened UID", sceKernelRegisterCallbackToEvent(opened, cb));
    PRINT("set with notification through the creating UID",
        sceKernelSetEventWithNotifyCallback(event, EVENT_BIT_A, 0, 0x11));
    check("before the close", cb, opened, event);

    PRINT("close the opened UID", sceKernelCloseSimpleEvent(opened));
    PRINT("set with notification through the creating UID after the close",
        sceKernelSetEventWithNotifyCallback(event, EVENT_BIT_B, 0, 0x22));
    check("after the close", cb, opened, event);

    PRINT("unregister through the creating UID", sceKernelUnregisterCallbackFromEvent(event, cb));
    PRINT("unregister through the creating UID again",
        sceKernelUnregisterCallbackFromEvent(event, cb));

    PRINT("delete the event", sceKernelDeleteSimpleEvent(event));
    PRINT("delete the callback", sceKernelDeleteCallback(cb));
    test_exit();
    return 0;
}
