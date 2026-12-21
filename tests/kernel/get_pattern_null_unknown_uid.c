// sceKernelGetEventPattern with a NULL out pointer and a UID that is unknown or deleted. Cases: an
// unknown UID into a NULL pointer, and a deleted simple event into a NULL pointer. Both pass NULL,
// so they are at the end of main.
//
// On a PS Vita TV on firmware 3.65 both give 0x80028201 (UNKNOWN_EVENT_ID), so the UID is looked up
// before the pointer is used.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

int main(void) {
    // The event is created and deleted before the NULL cases, so the last case uses a deleted UID
    const SceUID deleted = sceKernelCreateSimpleEvent("deleted", 0, 0, NULL);
    PRINT("create the simple event", test_created(deleted));
    PRINT("delete the simple event", sceKernelDeleteSimpleEvent(deleted));
    PRINT("get the pattern of an unknown UID into a NULL pointer", sceKernelGetEventPattern(0x12345, NULL));
    PRINT("get the pattern of a deleted simple event into a NULL pointer", sceKernelGetEventPattern(deleted, NULL));
    test_exit();
    return 0;
}
