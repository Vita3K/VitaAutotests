// Calls sceKernelUnregisterCallbackFromEvent with five pairs of event and callback UIDs, and
// prints the error each call returns. The cases:
// - a: an unknown event UID with an unknown callback UID.
// - b: an event that was deleted, with a callback that was registered to it before the delete.
// - c: a valid event with an unknown callback UID.
// - d: a valid event with a semaphore's UID as the callback.
// - e: a valid event with a valid callback that was never registered to it.
// The results are printed in that order. Everything the test made is deleted at the end.
//
// On a PS Vita TV on firmware 3.65 the create, register and delete calls all return 0x00000000.
// Case a, with an unknown event UID and an unknown callback UID, returns 0x80028201
// (UNKNOWN_EVENT_ID). Case b, a deleted event with a callback registered to it, returns the same.
// With a valid event, case c, an unknown callback UID returns 0x800280A1 (UNKNOWN_CALLBACK_ID).
// Case d, a semaphore's UID as the callback, and case e, a valid callback never registered to
// the event, both return 0x800280A3 (CALLBACK_NOT_REGISTERED).

#include "test.h"
#include "threadmgr_extra.h"

static int noop_callback(int notify_id, int count, int arg, void *common) {
    (void)notify_id;
    (void)count;
    (void)arg;
    (void)common;
    return 0;
}

int main(void) {
    const SceUID event = sceKernelCreateSimpleEvent("unregister order", 0, 0, NULL);
    const SceUID sema = sceKernelCreateSema("unregister order", 0, 0, 1, NULL);
    const SceUID cb = sceKernelCreateCallback("unregister order", 0, noop_callback, NULL);
    PRINT("create the event", test_created(event));
    PRINT("create the semaphore", test_created(sema));
    PRINT("create the callback", test_created(cb));

    PRINT("a: unknown event and unknown callback", sceKernelUnregisterCallbackFromEvent(0x12345, 0x12346));

    const SceUID doomed = sceKernelCreateSimpleEvent("unregister doomed", 0, 0, NULL);
    PRINT("create the event to delete", test_created(doomed));
    PRINT("register the callback to the event to delete", sceKernelRegisterCallbackToEvent(doomed, cb));
    PRINT("delete the event", sceKernelDeleteSimpleEvent(doomed));
    PRINT("b: deleted event and registered callback", sceKernelUnregisterCallbackFromEvent(doomed, cb));

    PRINT("c: valid event and unknown callback", sceKernelUnregisterCallbackFromEvent(event, 0x12345));
    PRINT("d: valid event and a semaphore as the callback", sceKernelUnregisterCallbackFromEvent(event, sema));
    PRINT("e: valid event and a callback never registered", sceKernelUnregisterCallbackFromEvent(event, cb));

    sceKernelDeleteCallback(cb);
    sceKernelDeleteSema(sema);
    sceKernelDeleteSimpleEvent(event);
    test_exit();
    return 0;
}
