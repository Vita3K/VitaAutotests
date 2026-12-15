// Whether a timer call leaves TPIDRURO, the thread's TLS pointer, unchanged after it fails and
// after it succeeds. Each case reads TPIDRURO before the call and again right after it, before
// anything is printed. The cases:
// - sceKernelCreateTimer with attribute 0x1 and no option
// - sceKernelCreateTimer with an option word of 5
// - sceKernelCreateTimer with no option, then sceKernelDeleteTimer on its UID
// - sceKernelDeleteTimer on the same UID again
// Each case prints the error code the call returned, or 0 for a created timer, and whether TPIDRURO
// is unchanged.
//
// On a PS Vita TV on firmware 3.65 attribute 0x1 gives 0x8002000E (ILLEGAL_ATTR), the option word
// of 5 gives 0x8002000B (ILLEGAL_SIZE), the plain create and the delete work, and the second delete
// gives 0x80028241 (UNKNOWN_TIMER_ID). TPIDRURO is unchanged after every call.
#include "registers.h"
#include "test.h"
#include "threadmgr_extra.h"

int main(void) {
    const SceUInt32 five = 5;
    unsigned int before, after;
    SceUID timer;
    SceInt32 result;

    // Attribute 0x1 with no option word
    before = get_tpidruro();
    result = sceKernelCreateTimer("tpidruro bad attr", 0x1, NULL);
    after = get_tpidruro();
    PRINT("create with attribute 0x1 the error", result);
    PRINT("create with attribute 0x1 tpidruro unchanged", after == before);
    if (result >= 0)
        sceKernelDeleteTimer(result);

    // An option word of 5
    before = get_tpidruro();
    result = sceKernelCreateTimer("tpidruro bad size", 0, &five);
    after = get_tpidruro();
    PRINT("create with option word 5 the error", result);
    PRINT("create with option word 5 tpidruro unchanged", after == before);
    if (result >= 0)
        sceKernelDeleteTimer(result);

    // A create that succeeds, which the next two cases use
    before = get_tpidruro();
    timer = sceKernelCreateTimer("tpidruro ok", 0, NULL);
    after = get_tpidruro();
    PRINT("create with no option the result", test_created(timer));
    PRINT("create with no option tpidruro unchanged", after == before);

    // Deleting the timer succeeds
    before = get_tpidruro();
    result = sceKernelDeleteTimer(timer);
    after = get_tpidruro();
    PRINT("delete the timer the result", result);
    PRINT("delete the timer tpidruro unchanged", after == before);

    // The timer is gone, and nothing was created since the delete
    before = get_tpidruro();
    result = sceKernelDeleteTimer(timer);
    after = get_tpidruro();
    PRINT("delete the timer again the error", result);
    PRINT("delete the timer again tpidruro unchanged", after == before);

    test_exit();
    return 0;
}
