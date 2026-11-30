// Which error a timer call gives first when more than one argument is wrong. The timer is stopped
// and never fires, and U is a UID that isn't an object. The cases:
// - sceKernelSetTimerEvent with a bad type, a NULL interval and U, in each combination
// - the timer calls that write a value, on U with a pointer, which value they leave there, and on
//   U with no pointer, then sceKernelGetTimerEventRemainingTime on the timer with no pointer and
//   with a pointer while no event is set
// - sceKernelSetTimerTime on U with no time to read
// - sceKernelGetTimerInfo with sizes past the struct, on U and on the timer, and with no struct
// - sceKernelCreateTimer with option words of 0 to 0xFFFFFFFF, and with an option word of 5 next
//   to a NULL name, an attribute no timer takes and a name too long for an openable timer
//
// On a PS Vita TV on firmware 3.65 the type is checked before the interval, so a type of 2 or -1
// gives 0x8002000C with or without an interval, a type of 0 or 1 without one gives 0x80020006, and
// U comes first of all with 0x80028241. The calls that write a value check U before the pointer, so
// a NULL pointer on U gives 0x80028241 and the value of a call with a pointer on U is left at 0 in
// both words. The remaining time on the timer with no pointer gives 0x80020006, and with a pointer
// and no event set gives 0x80028242 and leaves 0 in both words. The NULL pointer cases run last.
// The time to set is read before U is looked up, so a NULL one gives 0x80022005. A size past 0x60
// gives 0x8002710B before U is looked up and a size up to 0x60 gives 0x80028241 for U. A create
// with an option word up to 4 works, and one past it gives 0x8002000B. The name and the attribute
// are checked before the option word, so a NULL name gives 0x80020006, the attribute 0x1 gives
// 0x8002000E, and a 32 character name with the openable attribute gives 0x80024002.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define UNKNOWN_UID 0x12345
#define NOT_DONE 0xEE
#define CLOCK_NOT_DONE 0xEEEEEEEEEEEEEEEEULL

// Prints both words of a clock a call left
static void print_clock(const char *name, SceKernelSysClock clock) {
    PRINTF((SceUInt32)clock, "%s, low word", name);
    PRINTF((SceUInt32)(clock >> 32), "%s, high word", name);
}

static void print_create(const char *name, SceUID uid) {
    PRINT(name, test_created(uid));
    if (uid >= 0)
        sceKernelDeleteTimer(uid);
}

int main(void) {
    const SceUID timer = sceKernelCreateTimer("timer", 0, NULL);
    SceUInt64 interval = 1000000;

    // The type, the interval and the UID of the event
    PRINT("event of type 2 with an interval", sceKernelSetTimerEvent(timer, 2, &interval, 0));
    PRINT("event of type -1 with an interval", sceKernelSetTimerEvent(timer, -1, &interval, 0));
    PRINT("event of type 0 on U with an interval", sceKernelSetTimerEvent(UNKNOWN_UID, TIMER_TYPE_SET_EVENT, &interval, 0));
    TimerInfo info = { .size = sizeof(info) };
    sceKernelGetTimerInfo(timer, &info);
    PRINT("the failed events left the interval at 0", info.interval == 0);
    PRINT("the failed events left the schedule at 0", info.schedule == 0);

    // The calls that write a value
    SceKernelSysClock clock = CLOCK_NOT_DONE;
    SceUInt32 waiting = NOT_DONE;
    PRINT("get the time on U", sceKernelGetTimerTime(UNKNOWN_UID, &clock));
    print_clock("the time it left", clock);
    clock = CLOCK_NOT_DONE;
    PRINT("get the base on U", sceKernelGetTimerBase(UNKNOWN_UID, &clock));
    print_clock("the base it left", clock);
    clock = CLOCK_NOT_DONE;
    PRINT("get the remaining time on U", sceKernelGetTimerEventRemainingTime(UNKNOWN_UID, &clock));
    print_clock("the remaining time it left", clock);
    PRINT("cancel U", sceKernelCancelTimer(UNKNOWN_UID, &waiting));
    PRINT("the count it left", waiting);
    clock = CLOCK_NOT_DONE;
    PRINT("get the remaining time with no event set", sceKernelGetTimerEventRemainingTime(timer, &clock));
    print_clock("the remaining time it left with no event set", clock);

    // The size of the info
    static union {
        TimerInfo info;
        unsigned char bytes[0x200];
    } big;
    const SceSize sizes[] = { 0x100, 0x64, 0x60, 0 };
    for (unsigned int i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        sceClibMemset(&big, 0xEE, sizeof(big));
        big.info.size = sizes[i];
        PRINTF(sceKernelGetTimerInfo(UNKNOWN_UID, &big.info), "info on U with a size of 0x%X", (unsigned)sizes[i]);
        sceClibMemset(&big, 0xEE, sizeof(big));
        big.info.size = sizes[i];
        PRINTF(sceKernelGetTimerInfo(timer, &big.info), "info on the timer with a size of 0x%X", (unsigned)sizes[i]);
    }

    // The option word of a create
    const unsigned int words[] = { 0, 4, 5, 0x100, 0xFFFFFFFF };
    for (unsigned int i = 0; i < sizeof(words) / sizeof(words[0]); i++) {
        const unsigned int opt = words[i];
        char name[48];
        sceClibSnprintf(name, sizeof(name), "create with an option word of 0x%X", opt);
        print_create(name, sceKernelCreateTimer("opt", 0, &opt));
    }
    const unsigned int five = 5;
    print_create("create with attribute 0x1 and an option word of 5", sceKernelCreateTimer("opt", 0x1, &five));
    print_create("create with a 32 character openable name and an option word of 5",
        sceKernelCreateTimer("abcdefghijklmnopqrstuvwxyz012345", SCE_KERNEL_ATTR_OPENABLE, &five));

    // The NULL pointers last, so a call that reads one can't hide the checks above
    PRINT("event of type 2 with no interval", sceKernelSetTimerEvent(timer, 2, NULL, 0));
    PRINT("event of type 0 with no interval", sceKernelSetTimerEvent(timer, TIMER_TYPE_SET_EVENT, NULL, 0));
    PRINT("event of type 1 with no interval", sceKernelSetTimerEvent(timer, TIMER_TYPE_PULSE_EVENT, NULL, 0));
    PRINT("event of type 2 on U with no interval", sceKernelSetTimerEvent(UNKNOWN_UID, 2, NULL, 0));
    PRINT("event of type 0 on U with no interval", sceKernelSetTimerEvent(UNKNOWN_UID, TIMER_TYPE_SET_EVENT, NULL, 0));
    PRINT("get the time on U with no pointer", sceKernelGetTimerTime(UNKNOWN_UID, NULL));
    PRINT("get the base on U with no pointer", sceKernelGetTimerBase(UNKNOWN_UID, NULL));
    PRINT("get the remaining time on U with no pointer", sceKernelGetTimerEventRemainingTime(UNKNOWN_UID, NULL));
    PRINT("cancel U with no pointer", sceKernelCancelTimer(UNKNOWN_UID, NULL));
    PRINT("get the remaining time with no pointer", sceKernelGetTimerEventRemainingTime(timer, NULL));
    PRINT("set the time on U with no time", sceKernelSetTimerTime(UNKNOWN_UID, NULL));
    PRINT("info on U with no struct", sceKernelGetTimerInfo(UNKNOWN_UID, NULL));
    print_create("create with a NULL name and an option word of 5", sceKernelCreateTimer(NULL, 0, &five));

    sceKernelDeleteTimer(timer);
    test_exit();
    return 0;
}
