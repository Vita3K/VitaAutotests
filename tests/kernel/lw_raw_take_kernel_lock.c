// A lightweight mutex taken by writing its work area, the way the user library's lock does, and
// then the calls that go to the kernel. The main thread writes its UID to word 0 and 1 to word 2 of
// a free mutex, then reads the info. A thread W locks with a 200 ms timeout, and the test prints
// W's result and the words after W gave up. Then the main thread unlocks, the test prints the
// words, and a thread W2 locks and unlocks with a 200 ms timeout.
//
// On a PS Vita TV on firmware 3.65 the info reads the owner and the count from the words, so it
// names the main thread with count 1. W's lock finds word 0 taken, raises word 1 to 1 and times out
// with 0x80028005, leaving words 0 and 2 as they were. The main thread's unlock gives 0, clears
// words 0 and 2 and leaves word 1 at 1. W2 then locks and unlocks with 0.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

static SceKernelLwMutexWork mutex;
static volatile int lock_result = 0xDEAD, unlock_result = 0xDEAD;

static volatile unsigned int *words(void) { return (volatile unsigned int *)&mutex; }

// Locks the mutex for at most 200 ms, and unlocks it if that worked
static int locker(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = 200000;
    lock_result = sceKernelLockLwMutex(&mutex, 1, &timeout);
    if (lock_result == 0)
        unlock_result = sceKernelUnlockLwMutex(&mutex, 1);
    return 0;
}

static void print_words(const char *step, SceUID owner) {
    PRINTF(words()[0] == (unsigned int)owner, "%s: word 0 is the owner's UID", step);
    PRINTF(words()[0] == 0, "%s: word 0 is 0", step);
    PRINTF(words()[1], "%s: word 1", step);
    PRINTF(words()[2], "%s: word 2", step);
}

int main(void) {
    const SceUID main_thread = sceKernelGetThreadId();
    PRINT("create", sceKernelCreateLwMutex(&mutex, "lw", 0, 0, NULL));

    words()[0] = (unsigned int)main_thread;
    words()[2] = 1;
    LwMutexInfo info = { .size = sizeof(info) };
    PRINT("info", sceKernelGetLwMutexInfo(&mutex, &info));
    PRINT("info owner is the main thread", info.currentOwnerId == main_thread);
    PRINT("info count", info.currentCount);

    const SceUID w = test_start_thread(locker);
    test_join_thread(w);
    PRINT("W's lock", lock_result);
    print_words("after W", main_thread);

    PRINT("the main thread's unlock", sceKernelUnlockLwMutex(&mutex, 1));
    print_words("after the unlock", main_thread);

    lock_result = unlock_result = 0xDEAD;
    const SceUID w2 = test_start_thread(locker);
    test_join_thread(w2);
    PRINT("W2's lock", lock_result);
    PRINT("W2's unlock", unlock_result);

    PRINT("delete", sceKernelDeleteLwMutex(&mutex));
    test_exit();
    return 0;
}
