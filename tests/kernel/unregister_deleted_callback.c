// Unregistering a callback that was deleted while it was still registered to a simple event. The
// test measures what the event does with the registration of a deleted callback. The cases are:
// - a: a callback is registered to an event and deleted, then unregistered twice.
// - b: a callback is registered to an event and deleted, then the event is set with notification,
//   and the deleted callback is unregistered after the set.
// - c: a callback is created and deleted before it is registered to an event.
//
// On a PS Vita TV on firmware 3.65 registering a live callback returns 0 in cases a and b, and
// deleting a callback returns 0 in all three cases. Unregistering a deleted callback returns
// 0x800280A1 (UNKNOWN_CALLBACK_ID) in case a, on both calls, and in case b. A set with notification
// in case b still returns 0 after the callback was deleted. Registering a callback that was deleted
// first returns 0x800280A1 in case c.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

// The callback of every case. No case lets it run, since each one deletes it before any set.
static int empty_callback(int notify_id, int count, int arg, void *common) {
    (void)notify_id;
    (void)count;
    (void)arg;
    (void)common;
    return 0;
}

int main(void) {
    // Case a: unregister a callback twice after it was deleted
    const SceUID event_a = sceKernelCreateSimpleEvent("lazy a", 0, 0, NULL);
    const SceUID cb_a = sceKernelCreateCallback("doomed a", 0, empty_callback, NULL);
    PRINT("case a: register the callback", sceKernelRegisterCallbackToEvent(event_a, cb_a));
    PRINT("case a: delete the callback", sceKernelDeleteCallback(cb_a));
    PRINT("case a: unregister the deleted callback", sceKernelUnregisterCallbackFromEvent(event_a, cb_a));
    PRINT("case a: unregister the deleted callback again", sceKernelUnregisterCallbackFromEvent(event_a, cb_a));
    sceKernelDeleteSimpleEvent(event_a);

    // Case b: a set with notification after the callback was deleted, then unregister it
    const SceUID event_b = sceKernelCreateSimpleEvent("lazy b", 0, 0, NULL);
    const SceUID cb_b = sceKernelCreateCallback("doomed b", 0, empty_callback, NULL);
    PRINT("case b: register the callback", sceKernelRegisterCallbackToEvent(event_b, cb_b));
    PRINT("case b: delete the callback", sceKernelDeleteCallback(cb_b));
    PRINT("case b: set with notification", sceKernelSetEventWithNotifyCallback(event_b, EVENT_BIT_A, 0, 0x21));
    PRINT("case b: unregister the deleted callback", sceKernelUnregisterCallbackFromEvent(event_b, cb_b));
    sceKernelDeleteSimpleEvent(event_b);

    // Case c: register a callback that was deleted before the registration
    const SceUID event_c = sceKernelCreateSimpleEvent("lazy c", 0, 0, NULL);
    const SceUID cb_c = sceKernelCreateCallback("doomed c", 0, empty_callback, NULL);
    PRINT("case c: delete the callback first", sceKernelDeleteCallback(cb_c));
    PRINT("case c: register the deleted callback", sceKernelRegisterCallbackToEvent(event_c, cb_c));
    sceKernelDeleteSimpleEvent(event_c);

    test_exit();
    return 0;
}
