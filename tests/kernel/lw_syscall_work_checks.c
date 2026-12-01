// The thread manager's lightweight mutex lock and unlock calls, which libkernel reaches when its
// own take or free can't finish, given a NULL work area, a copy of a live work area, bad counts and
// a mutex another thread holds. The cases:
// - the lock and the unlock call with a NULL work area
// - the lock and the unlock call on a copy of a free mutex's work area, then the words of the copy
//   and of the original
// - a lock with count 0 and count 2 on a mutex without the recursive attribute
// - a lock of a free mutex through the call, the words, an unlock of 2 and of 0, an unlock of 1
// - the unlock call on a mutex a thread T holds
//
// On a PS Vita TV on firmware 3.65 the lock and the unlock call give 0x80020006 for a NULL work
// area and for the copy, and leave the words of both areas as they were. The lock gives 0x8002000F
// for count 0 and count 2. The lock of the free mutex gives 0, writes the main thread to word 0
// and 1 to word 2, the unlocks of 2 and of 0 give 0x8002000F, and the unlock of 1 gives 0 and
// clears word 0. The unlock of the free mutex and of the mutex T holds give 0x80028186, and word 0
// still names T.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>

#include "syscalls.h"
#include "test.h"
#include "threadmgr_extra.h"

static SceKernelLwMutexWork mutex;
static SceKernelLwMutexWork copy;
static SceUID gate;
static volatile int holder_locked;

static volatile unsigned int *words(SceKernelLwMutexWork *work) { return (volatile unsigned int *)work; }

// Locks the mutex and holds it until the main thread opens the gate
static int holder(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    sceKernelLockLwMutex(&mutex, 1, NULL);
    holder_locked = 1;
    sceKernelWaitSema(gate, 1, NULL);
    sceKernelUnlockLwMutex(&mutex, 1);
    return 0;
}

int main(void) {
    const SceUID main_thread = sceKernelGetThreadId();
    sceKernelCreateLwMutex(&mutex, "lw", 0, 0, NULL);
    gate = sceKernelCreateSema("gate", 0, 0, 1, NULL);

    PRINT("lock with no work area", syscall_lock_lw_mutex(NULL, 1, NULL, 0));
    PRINT("unlock with no work area", syscall_unlock_lw_mutex(NULL, 1));

    sceClibMemcpy(&copy, &mutex, sizeof(copy));
    PRINT("lock of the copy", syscall_lock_lw_mutex(&copy, 1, NULL, 0));
    PRINT("unlock of the copy", syscall_unlock_lw_mutex(&copy, 1));
    PRINT("the copy's word 0", words(&copy)[0]);
    PRINT("the copy's word 2", words(&copy)[2]);
    PRINT("the original's word 0", words(&mutex)[0]);

    PRINT("lock with count 0", syscall_lock_lw_mutex(&mutex, 0, NULL, 0));
    PRINT("lock with count 2", syscall_lock_lw_mutex(&mutex, 2, NULL, 0));

    PRINT("lock of the free mutex", syscall_lock_lw_mutex(&mutex, 1, NULL, 0));
    PRINT("word 0 is the main thread", words(&mutex)[0] == (unsigned int)main_thread);
    PRINT("word 2", words(&mutex)[2]);
    PRINT("unlock of 2", syscall_unlock_lw_mutex(&mutex, 2));
    PRINT("unlock of 0", syscall_unlock_lw_mutex(&mutex, 0));
    PRINT("unlock of 1", syscall_unlock_lw_mutex(&mutex, 1));
    PRINT("word 0 after it", words(&mutex)[0]);
    PRINT("unlock of the free mutex", syscall_unlock_lw_mutex(&mutex, 1));

    const SceUID t = test_start_thread(holder);
    TEST_WAIT_FOR(holder_locked);
    PRINT("unlock of the mutex T holds", syscall_unlock_lw_mutex(&mutex, 1));
    PRINT("word 0 still names T", words(&mutex)[0] == (unsigned int)t);
    sceKernelSignalSema(gate, 1);
    test_join_thread(t);

    sceKernelDeleteLwMutex(&mutex);
    sceKernelDeleteSema(gate);
    test_exit();
    return 0;
}
