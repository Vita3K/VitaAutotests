// Which error sceKernelSetEventFlag gives for a pattern of 0 when the UID is bad, and what a zero
// set does to a live flag. The cases:
// - a set with pattern 0 on an unknown UID
// - a set with pattern 0 on a flag that was deleted
// - a set with pattern 0 on a live flag with bits 0x3, then a poll for those bits
// Every flag the test makes is deleted at the end.
//
// On a PS Vita TV on firmware 3.65 the zero set on an unknown UID and on a deleted flag both give
// 0x800280E1 (UNKNOWN_EVF_ID). On a live flag the zero set returns 0, and the poll after it finds
// the bits 0x3 unchanged.
#include "test.h"
#include "threadmgr_extra.h"

#define UNKNOWN_UID 0x12345

int main(void) {
    // A set with pattern 0 on a UID that was never made
    PRINT("set unknown UID with pattern 0", sceKernelSetEventFlag(UNKNOWN_UID, 0));

    // A set with pattern 0 on a flag after it was deleted
    const SceUID deleted = sceKernelCreateEventFlag("deleted", 0, 0, NULL);
    PRINT("create the flag to delete", test_created(deleted));
    PRINT("delete the flag", sceKernelDeleteEventFlag(deleted));
    PRINT("set deleted flag with pattern 0", sceKernelSetEventFlag(deleted, 0));

    // A set with pattern 0 on a live flag, then a poll for the bits the flag starts with
    const SceUID live = sceKernelCreateEventFlag("flag", 0, 0x3, NULL);
    PRINT("create the live flag", test_created(live));
    PRINT("set live flag with pattern 0", sceKernelSetEventFlag(live, 0));
    unsigned int bits = 0xDEAD;
    PRINT("poll after the zero set", sceKernelPollEventFlag(live, 0x3, SCE_EVENT_WAITAND, &bits));
    PRINT("bits after the zero set", bits);
    PRINT("delete the live flag", sceKernelDeleteEventFlag(live));

    test_exit();
    return 0;
}
