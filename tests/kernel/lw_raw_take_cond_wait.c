// A lightweight condition variable wait on a mutex taken by writing its work area, the way the user
// library's lock does. Round one: the main thread writes its UID to word 0 and 1 to word 2 of a
// free mutex, waits on the condition with a 200 ms timeout, and the test prints the result and the
// words after it, then unlocks. Round two, on a recursive mutex: the main thread writes its UID and
// 2, waits again, and a thread P prints the words while the main thread waits.
//
// On a PS Vita TV on firmware 3.65 the wait takes the written words as a lock of the main thread:
// it times out with 0x80028005 and the main thread holds the mutex again after it, with word 2 back
// at the count it wrote, and the unlock gives 0 and clears word 0. The wait unlocks only 1 of a
// recursive count, so during the wait of round two word 0 still names the main thread and word 2
// is 1.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

static SceKernelLwMutexWork mutex;
static SceKernelLwCondWork cond;
static SceUID main_thread;
static volatile unsigned int seen_owner = 0xDEAD, seen_count = 0xDEAD;

static volatile unsigned int *words(void) { return (volatile unsigned int *)&mutex; }

static SceUInt32 wait_type_of(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    sceKernelGetThreadInfo(thread, &info);
    return info.waitType;
}

// Reads words 0 and 2 once the main thread waits on the condition
static int peeker(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    TEST_WAIT_FOR(wait_type_of(main_thread) == WAIT_TYPE_LW_COND);
    seen_owner = words()[0];
    seen_count = words()[2];
    return 0;
}

static void run_round(const char *name, SceUInt32 attr, unsigned int count, int peek) {
    PRINTF(sceKernelCreateLwMutex(&mutex, "lw", attr, 0, NULL), "%s: create the mutex", name);
    PRINTF(sceKernelCreateLwCond(&cond, "cond", 0, &mutex, NULL), "%s: create the condition", name);
    words()[0] = (unsigned int)main_thread;
    words()[2] = count;

    seen_owner = seen_count = 0xDEAD;
    const SceUID p = peek ? test_start_thread(peeker) : -1;
    SceUInt32 timeout = 200000;
    PRINTF(sceKernelWaitLwCond(&cond, &timeout), "%s: the wait", name);
    if (p >= 0) {
        test_join_thread(p);
        PRINTF(seen_owner == 0, "%s: during the wait word 0 is 0", name);
        PRINTF(seen_owner == (unsigned int)main_thread, "%s: during the wait word 0 is the main thread", name);
        PRINTF(seen_count, "%s: during the wait word 2", name);
    }
    PRINTF(words()[0] == (unsigned int)main_thread, "%s: after the wait word 0 is the main thread", name);
    PRINTF(words()[2], "%s: after the wait word 2", name);
    PRINTF(sceKernelUnlockLwMutex(&mutex, count), "%s: the unlock", name);
    PRINTF(words()[0], "%s: word 0 after the unlock", name);

    sceKernelDeleteLwCond(&cond);
    sceKernelDeleteLwMutex(&mutex);
}

int main(void) {
    main_thread = sceKernelGetThreadId();
    run_round("plain", 0, 1, 0);
    run_round("recursive", LW_MUTEX_ATTR_RECURSIVE, 2, 1);
    test_exit();
    return 0;
}
