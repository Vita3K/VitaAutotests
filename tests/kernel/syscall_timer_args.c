// The timer calls _sceKernelSetTimerEvent, _sceKernelGetTimerTime and _sceKernelGetTimerBase, called
// directly, with a pointer the call can't read or can't write. The timer is stopped and never fires,
// and U is a UID that isn't an object. A bad pointer is the first page of the address space, an
// address at the end of a memory block with no page mapped after it, and one 4 bytes before that end,
// so only half of the 8 byte clock is mapped. The read only memory is a block opened with
// sceKernelOpenMemBlock with flags 0x10. The cases:
// - _sceKernelSetTimerEvent with a bad interval on U, on the timer with type 0 and 1, and on the
//   timer with type 2, then the interval and the schedule the timer has
// - the same call with an interval in read only memory, type 0 and type 1 each on a new timer,
//   and on U
// - _sceKernelGetTimerTime and _sceKernelGetTimerBase with a bad output and with a read only output
//   on U, and the value of a read only output after
// - the timer's time and base into writable memory, after the calls with a bad pointer failed
//
// The calls with a bad pointer run after the ones with a read only pointer.
//
// On a PS Vita TV on firmware 3.65 an interval in read only memory is read like any other, for type
// 0 and type 1. Type 2 gives 0x8002000C and U gives 0x80028241. Every bad interval gives 0x80022005
// and leaves the timer as it was. Getting the time or the base into a bad pointer or into read only
// memory gives 0x80022005, and the read only words stay the same. Setting a type 1 event on a timer
// that already had a type 0 event stopped the run there and lost its output, so each type gets its
// own timer.

#include <psp2/kernel/sysmem.h>

#include "block_past_end.h"
#include "syscalls.h"
#include "test.h"
#include "threadmgr_extra.h"

#define UNKNOWN_UID 0x12345
#define KIB 0x400
#define ENABLE_OPEN 0x4000
#define MARKER 0xA5A5A5A5
#define INTERVAL 1000000

// The option struct games pass, which ends at strBaseBlockName
typedef struct AllocOpt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUInt32 reserved;
    const char *baseBlockName;
} AllocOpt;

// Prints the interval and the schedule the timer has, as comparisons with what a set would leave
static void print_timer(const char *what, SceUID timer, int armed) {
    TimerInfo info = { .size = sizeof(info) };
    sceKernelGetTimerInfo(timer, &info);
    PRINTF(info.interval == (armed ? INTERVAL : 0), "%s, interval is as expected", what);
    PRINTF((info.schedule != 0) == armed, "%s, schedule is as expected", what);
    PRINTF(info.type, "%s, type", what);
}

int main(void) {
    AllocOpt opt = { .size = sizeof(opt), .attr = ENABLE_OPEN };
    const SceUID original = sceKernelAllocMemBlock("timer ro", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
        64 * KIB, (SceKernelAllocMemBlockOpt *)&opt);
    PRINT("allocate the original", test_created(original));
    const SceUID opened = original >= 0 ? sceKernelOpenMemBlock("timer ro", 0x10) : original;
    PRINT("open it read only", test_created(opened));
    if (opened < 0) {
        if (original >= 0)
            sceKernelFreeMemBlock(original);
        test_exit();
        return 0;
    }
    void *writable_base = NULL;
    void *readable_base = NULL;
    sceKernelGetMemBlockBase(original, &writable_base);
    sceKernelGetMemBlockBase(opened, &readable_base);
    volatile SceUInt32 *const writable = writable_base;
    const volatile SceUInt32 *const readable_words = readable_base;
    SceUInt64 *const readable = readable_base;
    // The clock the read only interval holds is at the start, and the marker words follow it
    *(SceUInt64 *)writable_base = INTERVAL;
    for (int i = 2; i < 64; i++)
        writable[i] = MARKER;

    const SceUID timer = sceKernelCreateTimer("timer", 0, NULL);
    PRINT("create the timer", test_created(timer));
    const SceUID pulse = sceKernelCreateTimer("pulse", 0, NULL);
    PRINT("create the pulse timer", test_created(pulse));
    const SceUID unarmed = sceKernelCreateTimer("unarmed", 0, NULL);
    PRINT("create the unarmed timer", test_created(unarmed));
    const SceUID fresh = sceKernelCreateTimer("fresh", 0, NULL);
    PRINT("create the second timer", test_created(fresh));
    const SceUID live = sceKernelCreateTimer("live", 0, NULL);
    PRINT("create the third timer", test_created(live));
    const int found = past_end_open();
    if (found <= 0) {
        if (found == 0)
            test_skip_late("no block with nothing mapped after it");
        else
            test_exit();
        return 0;
    }

    // A read only interval is read like any other. Each type gets a timer with no event set yet
    PRINT("event of type 0 with a read only interval", syscall_set_timer_event(timer, TIMER_TYPE_SET_EVENT, readable, 0));
    print_timer("the read only interval of type 0", timer, 1);
    PRINT("event of type 1 with a read only interval", syscall_set_timer_event(pulse, TIMER_TYPE_PULSE_EVENT, readable, 0));
    print_timer("the read only interval of type 1", pulse, 1);
    PRINT("event of type 0 on U with a read only interval", syscall_set_timer_event(UNKNOWN_UID, TIMER_TYPE_SET_EVENT, readable, 0));
    PRINT("event of type 2 with a read only interval", syscall_set_timer_event(unarmed, 2, readable, 0));
    sceKernelDeleteTimer(timer);
    sceKernelDeleteTimer(pulse);
    sceKernelDeleteTimer(unarmed);

    // The timer for the bad pointers is new, so the schedule shows only what they do
    SceUInt64 *const bad[3] = { (SceUInt64 *)0x10, (SceUInt64 *)past_end_end(), (SceUInt64 *)(past_end_end() - 4) };
    const char *const names[3] = { "at 0x10", "past the block end", "half past the block end" };
    for (int i = 0; i < 3; i++) {
        PRINTF(syscall_set_timer_event(UNKNOWN_UID, TIMER_TYPE_SET_EVENT, bad[i], 0), "event of type 0 on U with an interval %s", names[i]);
        PRINTF(syscall_set_timer_event(fresh, TIMER_TYPE_SET_EVENT, bad[i], 0), "event of type 0 with an interval %s", names[i]);
        PRINTF(syscall_set_timer_event(fresh, TIMER_TYPE_PULSE_EVENT, bad[i], 0), "event of type 1 with an interval %s", names[i]);
        PRINTF(syscall_set_timer_event(fresh, 2, bad[i], 0), "event of type 2 with an interval %s", names[i]);
        print_timer(names[i], fresh, 0);
    }

    // The outputs. A failed call is checked for what it left in the read only words
    sceKernelStartTimer(live);
    for (int i = 0; i < 3; i++) {
        PRINTF(syscall_get_timer_time(UNKNOWN_UID, bad[i]), "get the time on U into %s", names[i]);
        PRINTF(syscall_get_timer_base(UNKNOWN_UID, bad[i]), "get the base on U into %s", names[i]);
    }
    PRINT("get the time on U into read only memory", syscall_get_timer_time(UNKNOWN_UID, readable + 2));
    PRINT("get the base on U into read only memory", syscall_get_timer_base(UNKNOWN_UID, readable + 2));
    int changed = 0;
    for (int i = 4; i < 64; i++)
        changed |= readable_words[i] != MARKER;
    PRINT("the read only words changed", changed);
    SceUInt64 value = 0;
    PRINT("get the time after the failures", syscall_get_timer_time(live, &value));
    PRINT("get the base after the failures", syscall_get_timer_base(live, &value));

    sceKernelDeleteTimer(live);
    sceKernelDeleteTimer(fresh);
    past_end_close();
    sceKernelCloseMemBlock(opened);
    sceKernelFreeMemBlock(original);
    test_exit();
    return 0;
}
