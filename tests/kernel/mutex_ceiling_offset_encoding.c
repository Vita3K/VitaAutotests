// How sceKernelCreateMutex takes a ceiling priority with the offset flag 0x10000000 set. Each
// ceiling is 0x10000100 plus an offset, and the test prints the result of each create and the
// values the mutex info reports. The main thread priority is set to 0xA0 first. The cases:
// - offset 0, offset -0x20 and offset +0x1F
// - offset +0x20, offset -0x21 and offset -0x40
// - no offset flag, with the value 0x100
// - offset 0 and offset +1, each with an init count of 1
// A mutex with an init count is unlocked, and every created mutex is deleted before the next case.
//
// On a PS Vita TV on firmware 3.65 the priority change returns 0 and the main thread then reads
// 0xA0. Offsets 0, -0x20 and +0x1F create the mutex, with info ceilings of 0xA0, 0x80 and 0xBF.
// Offsets +0x20, -0x21 and -0x40, the value 0x100 with no offset flag, and offset +1 with an init
// count of 1 fail the create with 0x80028023 (ILLEGAL_PRIORITY), and print no info lines. With an
// init count of 1, offset 0 creates with the ceiling 0xA0, a count of 1 after the create, and the
// caller owns it.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define BASE_PRIORITY 0xA0

static const struct {
    const char *name;
    int ceiling;
    int init_count;
} cases[] = {
    { "offset 0", 0x10000100, 0 },
    { "offset -0x20", 0x100000E0, 0 },
    { "offset +0x1F", 0x1000011F, 0 },
    { "offset +0x20", 0x10000120, 0 },
    { "offset -0x21", 0x100000DF, 0 },
    { "offset -0x40", 0x100000C0, 0 },
    { "no offset flag, 0x100", 0x100, 0 },
    { "offset 0 with init count 1", 0x10000100, 1 },
    { "offset +1 with init count 1", 0x10000101, 1 },
};

static void run_case(const char *name, int ceiling, int init_count) {
    SceKernelMutexOptParam opt = { .size = sizeof(opt), .ceilingPriority = ceiling };
    const SceUID mutex = sceKernelCreateMutex("ceiling", SCE_KERNEL_MUTEX_ATTR_CEILING, init_count, &opt);
    PRINTF(test_created(mutex), "%s: the create", name);
    if (mutex < 0)
        return;

    MutexInfo info = { .size = sizeof(info) };
    sceKernelGetMutexInfo(mutex, (SceKernelMutexInfo *)&info);
    PRINTF(info.ceilingPriority, "%s: the ceiling in its info", name);
    if (init_count != 0) {
        PRINTF(info.currentCount, "%s: the count after the create", name);
        PRINTF(info.currentOwnerId == sceKernelGetThreadId(), "%s: the caller owns it", name);
        sceKernelUnlockMutex(mutex, 1);
    }
    sceKernelDeleteMutex(mutex);
}

int main(void) {
    PRINT("set the main thread priority", sceKernelChangeThreadPriority(0, BASE_PRIORITY));
    PRINT("the main thread priority", sceKernelGetThreadCurrentPriority());

    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        run_case(cases[i].name, cases[i].ceiling, cases[i].init_count);

    test_exit();
    return 0;
}
