// Which attribute bits sceKernelCreateTimer takes. Each of the 32 single bits is tried on its own,
// then a few combinations, and every timer that was made is deleted at once.
//
// On a PS Vita TV on firmware 3.65 the bits 0x80 (openable), 0x100 (auto reset), 0x800 (notify
// only the callbacks of the threads a notification wakes) and 0x2000 (queue waiters by priority)
// are the only ones the call takes. Every other single bit gives 0x8002000E, and so does any
// combination that has one of them, such as 0x40 with 0x80 or 0x4000 with 0x100.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define COMBOS 5

static SceInt32 try_attr(SceUInt32 attr) {
    const SceUID timer = sceKernelCreateTimer("attr", attr, NULL);
    if (timer < 0)
        return timer;
    sceKernelDeleteTimer(timer);
    return 0;
}

int main(void) {
    SceInt32 single[32], combo[COMBOS];
    static const SceUInt32 combos[COMBOS] = { 0x2980, 0x2981, 0x80 | 0x40, 0x4000 | 0x100, 0x2000 | 0x800 | 0x100 };
    for (int i = 0; i < 32; i++)
        single[i] = try_attr(1u << i);
    for (int i = 0; i < COMBOS; i++)
        combo[i] = try_attr(combos[i]);

    PRINT("attribute 0", try_attr(0));
    for (int i = 0; i < 32; i++)
        PRINTF(single[i], "attribute 0x%08X", 1u << i);
    for (int i = 0; i < COMBOS; i++)
        PRINTF(combo[i], "attribute 0x%08X", combos[i]);

    test_exit();
    return 0;
}
