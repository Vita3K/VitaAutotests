// The system bits of an openable simple event with the auto reset attribute. Every case makes a
// fresh event with the attribute 0x180 (openable and auto reset) and pattern 0. The tested bits
// are the create bit 0x4, the open bit 0x100 and the close bit 0x200.
// The cases:
// - the create bit of a new event: the pattern before the poll, then a poll for 0x4 and a second
//   poll for it, each with its result, the bits it got and the pattern after it
// - an event waited on for the open bit through the creating UID, and opened by its name while the
//   waiter is waiting. The waiter's result, the bits it got, and two comparisons for its user data:
//   whether the high word is the main thread's UID and whether the low word is the process ID. Then
//   the pattern after the open and a poll for 0x100. After a close of the opened UID, the pattern,
//   a poll for 0x200 and a second poll for it
// - an event opened by its name with no waiter. The pattern after the open, then a poll for 0x100
//   and a second poll for it, then the close of the opened UID, the pattern, a poll for 0x200 and
//   a second poll for it
// The waiter's wait has a 2 second timeout, and the test reads its values after the waiter ends.
//
// On a PS Vita TV on firmware 3.65 every create, open, close and delete returns 0. The pattern
// of a new event is 0x4 before the first poll. The first poll for 0x4 returns 0 with the bits 0x4,
// and the pattern is 0 after it. Each failing poll returns 0x80028202 (EVENT_COND): the second poll
// for 0x4, the poll for 0x100 after the waiter, the second poll for 0x200 in the waiter case, and
// the second polls for 0x100 and 0x200 in the case with no waiter. Each failed poll leaves the
// pattern as it was. The waiter's wait returns 0 with the bits 0x100, and its user data has the
// main thread's UID in the high word and the process ID in the low word. The pattern after the
// open is 0x4 with a waiter and 0x104 without one. After the close of the opened UID the pattern
// is 0x204 in both cases, and the first poll for 0x200 returns 0 with the bits 0x200.
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define CREATE_BIT 0x4
#define OPEN_BIT 0x100
#define CLOSE_BIT 0x200
#define AUTO_OPENABLE (SCE_KERNEL_ATTR_OPENABLE | EVENT_ATTR_AUTO_RESET)

static SceUID main_thread, process;
static SceUID event;
static volatile int wait_result;
static volatile SceUInt32 wait_bits;
static volatile SceUInt64 wait_user_data;

static int waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = TEST_WAIT_US;
    SceUInt32 bits = 0;
    SceUInt64 user_data = 0;
    wait_result = sceKernelWaitEvent(event, OPEN_BIT, &bits, &user_data, &timeout);
    wait_bits = bits;
    wait_user_data = user_data;
    return 0;
}

static SceUInt32 pattern_of(SceUID id) {
    SceUInt32 pattern = 0xDEAD;
    sceKernelGetEventPattern(id, &pattern);
    return pattern;
}

// The number of threads that wait on the event, or 0 if the call fails
static SceUInt32 waiting_threads(SceUID id) {
    EventInfo info = { .size = sizeof(info) };
    if (sceKernelGetEventInfo(id, &info) < 0)
        return 0;
    return info.numWaitThreads;
}

// Polls id for bit as the poll named what, and prints the result, the bits it got and the pattern
// after it. The bits are printed only when the poll works, since a failed poll leaves them out.
static void poll_print(const char *name, const char *what, SceUID id, SceUInt32 bit) {
    SceUInt32 bits = 0;
    SceUInt64 user_data = 0;
    const int polled = sceKernelPollEvent(id, bit, &bits, &user_data);
    PRINTF(polled, "%s: %s: result", name, what);
    if (polled >= 0)
        PRINTF(bits, "%s: %s: the bits it got", name, what);
    PRINTF(pattern_of(id), "%s: %s: the pattern after", name, what);
}

// The create bit that a new event starts with, polled for twice
static void create_bit_case(void) {
    const char *name = "create bit";
    event = sceKernelCreateSimpleEvent("AutoCreate", AUTO_OPENABLE, 0, NULL);
    PRINTF(test_created(event), "%s: create", name);
    PRINTF(pattern_of(event), "%s: the pattern before the poll", name);
    poll_print(name, "first poll for 0x4", event, CREATE_BIT);
    poll_print(name, "second poll for 0x4", event, CREATE_BIT);
    PRINTF(sceKernelDeleteSimpleEvent(event), "%s: delete", name);
}

// A waiter for the open bit, woken by the open of the event by its name
static void open_with_waiter_case(void) {
    const char *name = "open with a waiter";
    event = sceKernelCreateSimpleEvent("AutoWaited", AUTO_OPENABLE, 0, NULL);
    PRINTF(test_created(event), "%s: create", name);
    wait_result = 0xDEAD;
    wait_bits = 0;
    wait_user_data = 0;
    const SceUID thread = test_start_thread(waiter);
    TEST_WAIT_FOR(waiting_threads(event) == 1);
    const SceUID opened = sceKernelOpenSimpleEvent("AutoWaited");
    PRINTF(test_created(opened), "%s: open it by its name", name);
    test_join_thread(thread);
    PRINTF(wait_result, "%s: the waiter's result", name);
    PRINTF(wait_bits, "%s: the bits the waiter got", name);
    PRINTF((SceUInt32)(wait_user_data >> 32) == (SceUInt32)main_thread,
        "%s: the high word of the waiter's user data is the main thread", name);
    PRINTF((SceUInt32)wait_user_data == (SceUInt32)process,
        "%s: the low word of the waiter's user data is the process", name);
    PRINTF(pattern_of(event), "%s: the pattern after the open", name);
    poll_print(name, "poll for 0x100 after the waiter", event, OPEN_BIT);
    PRINTF(sceKernelCloseSimpleEvent(opened), "%s: close the opened UID", name);
    PRINTF(pattern_of(event), "%s: the pattern after the close", name);
    poll_print(name, "first poll for 0x200", event, CLOSE_BIT);
    poll_print(name, "second poll for 0x200", event, CLOSE_BIT);
    PRINTF(sceKernelDeleteSimpleEvent(event), "%s: delete", name);
}

// An open with no waiter, which leaves the open bit for a poll to take, then a close and a poll
static void open_without_waiter_case(void) {
    const char *name = "open without a waiter";
    event = sceKernelCreateSimpleEvent("AutoPolled", AUTO_OPENABLE, 0, NULL);
    PRINTF(test_created(event), "%s: create", name);
    const SceUID opened = sceKernelOpenSimpleEvent("AutoPolled");
    PRINTF(test_created(opened), "%s: open it by its name", name);
    PRINTF(pattern_of(event), "%s: the pattern after the open", name);
    poll_print(name, "first poll for 0x100", event, OPEN_BIT);
    poll_print(name, "second poll for 0x100", event, OPEN_BIT);
    PRINTF(sceKernelCloseSimpleEvent(opened), "%s: close the opened UID", name);
    PRINTF(pattern_of(event), "%s: the pattern after the close", name);
    poll_print(name, "first poll for 0x200", event, CLOSE_BIT);
    poll_print(name, "second poll for 0x200", event, CLOSE_BIT);
    PRINTF(sceKernelDeleteSimpleEvent(event), "%s: delete", name);
}

int main(void) {
    main_thread = sceKernelGetThreadId();
    process = sceKernelGetProcessId();

    create_bit_case();
    open_with_waiter_case();
    open_without_waiter_case();

    test_exit();
    return 0;
}
