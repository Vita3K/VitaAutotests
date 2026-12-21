// Whether a plain mutex, one created without the ceiling attribute, uses the ceiling in its option
// struct. The main thread creates the mutexes alone, and each one is deleted before the next
// create. The cases:
// - a ceiling of 0xC0 on a plain mutex, with an option size of 8 and an initial count of 0, which
//   prints the create's result, the attribute and the ceiling in its info
// - a ceiling of 0x100 on a plain mutex, with the same option size and initial count
// - the main thread at priority 0xA0, then a plain mutex with an initial count of 1 and a ceiling
//   of 0xC0, which prints the create's result, the priority before and after it, the current count
//   and the ceiling in its info
//
// On a PS Vita TV on firmware 3.65 every create works, also with the ceiling 0x100 that is no valid
// priority, and the info shows the attribute 0 and the ceiling 0 each time. The create with an
// initial count of 1 leaves the main thread at 0xA0, and its info shows the count 1.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define BASE_PRIORITY 0xA0
#define CEILING_ABOVE_BASE 0xC0

// Creates a plain mutex with the ceiling in its option struct, prints the create and, for a mutex
// that was created, its attribute and ceiling, then deletes it
static void plain_ceiling(int ceiling) {
    SceKernelMutexOptParam opt = { .size = sizeof(opt), .ceilingPriority = ceiling };
    const SceUID mutex = sceKernelCreateMutex("plain", 0, 0, &opt);
    PRINTF(test_created(mutex), "ceiling 0x%X on a plain mutex: the create", ceiling);
    if (mutex < 0)
        return;
    MutexInfo info = { .size = sizeof(info) };
    PRINTF(sceKernelGetMutexInfo(mutex, (SceKernelMutexInfo *)&info), "ceiling 0x%X on a plain mutex: the info call", ceiling);
    PRINTF(info.attr, "ceiling 0x%X on a plain mutex: the attribute in its info", ceiling);
    PRINTF(info.ceilingPriority, "ceiling 0x%X on a plain mutex: the ceiling in its info", ceiling);
    sceKernelDeleteMutex(mutex);
}

// Creates a plain mutex with an initial count of 1 and a ceiling above the main thread's priority,
// so the creator holds it, and prints the priority around the create along with the mutex's info
static void plain_ceiling_raised_creator(void) {
    PRINT("the priority change to 0xA0", sceKernelChangeThreadPriority(sceKernelGetThreadId(), BASE_PRIORITY));
    PRINT("the priority before the create", sceKernelGetThreadCurrentPriority());
    SceKernelMutexOptParam opt = { .size = sizeof(opt), .ceilingPriority = CEILING_ABOVE_BASE };
    const SceUID mutex = sceKernelCreateMutex("plain", 0, 1, &opt);
    PRINT("plain mutex with initial count 1 and ceiling 0xC0: the create", test_created(mutex));
    if (mutex >= 0) {
        PRINT("plain mutex with initial count 1 and ceiling 0xC0: the priority after the create",
              sceKernelGetThreadCurrentPriority());
        MutexInfo info = { .size = sizeof(info) };
        PRINT("plain mutex with initial count 1 and ceiling 0xC0: the info call",
              sceKernelGetMutexInfo(mutex, (SceKernelMutexInfo *)&info));
        PRINT("plain mutex with initial count 1 and ceiling 0xC0: the current count in its info",
              info.currentCount);
        PRINT("plain mutex with initial count 1 and ceiling 0xC0: the ceiling in its info",
              info.ceilingPriority);
        PRINT("plain mutex with initial count 1 and ceiling 0xC0: the unlock",
              sceKernelUnlockMutex(mutex, 1));
        sceKernelDeleteMutex(mutex);
    }
}

int main(void) {
    plain_ceiling(0xC0);
    plain_ceiling(0x100);
    plain_ceiling_raised_creator();
    test_exit();
    return 0;
}
