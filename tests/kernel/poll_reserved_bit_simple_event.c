// Polls of a simple event for the pattern bit 0x10000, which no simple event bit uses. The cases:
// - a poll for 0x10000 alone on an event with no game bits set, and a poll for an unset game bit on
//   the same event for comparison. Each poll prints its result and the out value it left.
// - a set of a game bit, then a poll for 0x10000 together with that game bit. The poll prints its
//   result, the out value, and the event pattern after it.
// The event is deleted at the end.
//
// On a PS Vita TV on firmware 3.65 the new event's pattern is 0x4. The poll for 0x10000 and the
// poll for the unset game bit both give 0x80028202 (EVENT_COND) and leave out at 0. With the game
// bit set, the poll for 0x10000 together with it returns 0 with out 0x01000000, so the bit 0x10000
// is not refused, and the pattern stays 0x01000004.
#include "test.h"
#include "threadmgr_extra.h"

#define OUT_MARKER 0xDEAD
#define RESERVED_BIT 0x10000

int main(void) {
    const SceUID event = sceKernelCreateSimpleEvent("reserved_e", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    PRINT("create the event", test_created(event));
    SceUInt32 pattern = 0;
    sceKernelGetEventPattern(event, &pattern);
    PRINT("the pattern before any poll", pattern);

    // Case 1: a poll for the reserved bit alone, on an event with no game bits set
    SceUInt32 out = OUT_MARKER;
    SceUInt64 data = 0;
    PRINTF(sceKernelPollEvent(event, RESERVED_BIT, &out, &data), "poll 0x10000 on a fresh simple event");
    PRINT("out after poll 0x10000", out);

    // Case 2: a poll for an unset game bit on the same event, for comparison with case 1
    out = OUT_MARKER;
    data = 0;
    PRINTF(sceKernelPollEvent(event, EVENT_BIT_B, &out, &data), "poll an unset bit on the same event");
    PRINT("out after poll of the unset bit", out);

    // Case 3: a poll for the reserved bit together with a set game bit
    const int set_result = sceKernelSetEvent(event, EVENT_BIT_A, 0);
    PRINT("set a game bit", set_result);
    out = OUT_MARKER;
    data = 0;
    PRINTF(sceKernelPollEvent(event, RESERVED_BIT | EVENT_BIT_A, &out, &data), "poll 0x10000 with the set game bit");
    PRINT("out after poll 0x10000 with the set game bit", out);
    sceKernelGetEventPattern(event, &pattern);
    PRINT("the pattern after that poll", pattern);

    PRINT("delete the event", sceKernelDeleteSimpleEvent(event));
    test_exit();
    return 0;
}
