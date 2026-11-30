// The attribute word in the info of an openable timer, through the UID its create gave and through
// the UID an open of its name gave. A timer with the attributes 0x80 and one with 0x180 (openable
// and auto reset) are each opened once. The cases, for each timer:
// - the opened UID differs from the creating UID
// - the attribute and the UID field of the info through the creating UID, and through the opened UID
// - the attribute through the creating UID after the opened one was closed
// A timer that isn't openable gives its attribute as it is through its only UID.
//
// On a PS Vita TV on firmware 3.65 the info through the creating UID has the attribute the create
// was given, and the info through the opened UID has that attribute with 0x80000 added, so 0x80080
// and 0x80180. The UID field is the UID the call was made with in both. Closing the opened UID
// leaves the creating UID's attribute as it was.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

static void print_info(const char *name, const char *how, SceUID uid) {
    TimerInfo info = { .size = sizeof(info) };
    PRINTF(sceKernelGetTimerInfo(uid, &info), "%s: info %s", name, how);
    PRINTF(info.attr, "%s: the attribute %s", name, how);
    PRINTF(info.timerId == uid, "%s: the UID field %s is the UID of the call", name, how);
}

static void check(const char *name, SceUInt32 attr) {
    const SceUID creating = sceKernelCreateTimer(name, attr, NULL);
    PRINTF(test_created(creating), "%s: create", name);
    print_info(name, "through the creating UID", creating);
    const SceUID opened = sceKernelOpenTimer(name);
    PRINTF(test_created(opened), "%s: open", name);
    PRINTF(opened != creating, "%s: the opened UID differs from the creating UID", name);
    print_info(name, "through the opened UID", opened);
    PRINTF(sceKernelCloseTimer(opened), "%s: close the opened UID", name);
    print_info(name, "through the creating UID after the close", creating);
    PRINTF(sceKernelDeleteTimer(creating), "%s: delete", name);
}

int main(void) {
    check("opened attr", SCE_KERNEL_ATTR_OPENABLE);
    check("opened attr auto", SCE_KERNEL_ATTR_OPENABLE | EVENT_ATTR_AUTO_RESET);

    const SceUID plain = sceKernelCreateTimer("plain attr", EVENT_ATTR_AUTO_RESET, NULL);
    print_info("plain attr", "through its UID", plain);
    sceKernelDeleteTimer(plain);

    test_exit();
    return 0;
}
