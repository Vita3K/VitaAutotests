// How a wait on several events maps the UIDs in its list to list positions. A result UID is the first
// list UID whose GUID matches. A UID that converts but names no event, like a semaphore, maps to its
// own position. A UID that doesn't convert maps to the first UID of the list that failed to convert.
// The main thread makes each call alone, in AND mode with a timeout of 1 s. Event A is a manual reset
// event with EVENT_BIT_A set, so each call ends at once after the other entries finish. Each entry
// prints its position in the list plus 1, or 0 for none of them, and its result. Cases:
// - an unknown UID, a semaphore and A
// - an unknown UID, a deleted event's UID and A, where the deleted UID prints 1 if it no longer
//   converts and 2 if it still converts
// - an unknown UID, a semaphore twice and A, where both semaphore entries print the first position
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define MAIN_PRIORITY 0x60
#define UNKNOWN_UID 0x12345
#define CALL_TIMEOUT 1000000
#define MAX_ENTRIES 4

static WaitEvent list[MAX_ENTRIES];
static ResultEvent results[MAX_ENTRIES];

// Returns the position of id in the first count entries of the list, counted from 1, or 0 for none
static int item_of(SceUID id, int count) {
    for (int i = 0; i < count; i++) {
        if (list[i].eventId == id)
            return i + 1;
    }
    return 0;
}

// Makes one AND wait on the first count entries of the list, and prints the call and each entry it filled
// under the case name
static void wait_and_print(const char *name, int count) {
    SceUInt32 timeout = CALL_TIMEOUT;
    sceClibMemset(results, 0xAA, sizeof(results));
    const int ret = sceKernelWaitMultipleEvents(list, count, EVENT_WAIT_MODE_AND, results, &timeout);
    PRINTF(ret, "%s: the call", name);
    for (int i = 0; i < count && i < ret; i++) {
        PRINTF(item_of(results[i].eventId, count), "%s: entry %d is the list's item", name, i);
        PRINTF(results[i].result, "%s: entry %d result", name, i);
    }
}

// An unknown UID, a semaphore and A
static void unknown_sema_and_a(void) {
    const SceUID a = sceKernelCreateSimpleEvent("a", EVENT_ATTR_MANUAL_RESET, EVENT_BIT_A, NULL);
    const SceUID sema = sceKernelCreateSema("sema", 0, 1, 1, NULL);
    list[0] = (WaitEvent){ UNKNOWN_UID, EVENT_BIT_A };
    list[1] = (WaitEvent){ sema, EVENT_BIT_A };
    list[2] = (WaitEvent){ a, EVENT_BIT_A };
    wait_and_print("unknown, semaphore, A", 3);
    sceKernelDeleteSimpleEvent(a);
    sceKernelDeleteSema(sema);
}

// An unknown UID, a deleted event's UID and A
static void unknown_deleted_and_a(void) {
    const SceUID a = sceKernelCreateSimpleEvent("a", EVENT_ATTR_MANUAL_RESET, EVENT_BIT_A, NULL);
    const SceUID deleted = sceKernelCreateSimpleEvent("deleted", EVENT_ATTR_MANUAL_RESET, 0, NULL);
    sceKernelDeleteSimpleEvent(deleted);
    list[0] = (WaitEvent){ UNKNOWN_UID, EVENT_BIT_A };
    list[1] = (WaitEvent){ deleted, EVENT_BIT_A };
    list[2] = (WaitEvent){ a, EVENT_BIT_A };
    wait_and_print("unknown, deleted, A", 3);
    sceKernelDeleteSimpleEvent(a);
}

// An unknown UID, a semaphore twice and A
static void unknown_sema_twice_and_a(void) {
    const SceUID a = sceKernelCreateSimpleEvent("a", EVENT_ATTR_MANUAL_RESET, EVENT_BIT_A, NULL);
    const SceUID sema = sceKernelCreateSema("sema", 0, 1, 1, NULL);
    list[0] = (WaitEvent){ UNKNOWN_UID, EVENT_BIT_A };
    list[1] = (WaitEvent){ sema, EVENT_BIT_A };
    list[2] = (WaitEvent){ sema, EVENT_BIT_A };
    list[3] = (WaitEvent){ a, EVENT_BIT_A };
    wait_and_print("semaphore twice, unknown first", 4);
    sceKernelDeleteSimpleEvent(a);
    sceKernelDeleteSema(sema);
}

int main(void) {
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    sceKernelChangeThreadPriority(0, MAIN_PRIORITY);
    // The main thread only moves to core 0 when it is next scheduled
    sceKernelDelayThread(1000);

    unknown_sema_and_a();
    unknown_deleted_and_a();
    unknown_sema_twice_and_a();

    test_exit();
    return 0;
}
