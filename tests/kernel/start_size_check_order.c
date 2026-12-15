// The order of the checks in the thread start call when the argument size is above the
// thread's stack. The cases:
// - a dormant thread with a 0x4000 stack, started with sizes 0x80000000 and 0xFFFFFFFF
//   and a 16 byte buffer, and with size 0x4001 and a buffer that holds it.
// - a thread waiting on a semaphore, started with sizes 0x4001, 0x80000000 and
//   0xFFFFFFFF and a buffer.
// - a NULL argument pointer with size 0x4001 on the dormant thread and on the waiting
//   thread. Then the dormant thread is started with size 0x4000 and a NULL pointer,
//   and is waited for.
// - an unmapped argument pointer with size 0x4001 on the dormant thread and on the
//   waiting thread.
// The unmapped pointer cases are last in main. The waiting thread is released at the end
// and waited for with a timeout.
//
// On a PS Vita TV on firmware 3.65 the thread and gate are created, the waiter is waiting on
// the gate, and the 0x4000 stack size reads back. Every start of the dormant thread with a
// size above the stack fails with 0x80020005 (INVALID_ARGUMENT), whether it has a buffer, a
// NULL pointer or an unmapped pointer, and the thread stays dormant. Every start of the
// waiting thread with a size above the stack fails with 0x80028028 (NOT_DORMANT), and the
// thread stays waiting on the gate. The start of the dormant thread with size 0x4000 and a
// NULL pointer succeeds, and its wait for the end returns 0. The entry then sees size 0 and
// a NULL argument pointer, and it ran. The wait for the end of the waiter returns 0.
#include "test.h"
#include "threadmgr_extra.h"

// The size and pointer kind the dormant thread saw, and whether it ran. The thread writes them, and
// main reads them after the thread has ended.
static volatile int entry_ran, entry_args, entry_argp_null;

// The semaphore the waiting thread blocks on until main signals it
static SceUID gate;

// Records what it was given, then returns
static int dormant_entry(SceSize args, void *argp) {
    entry_ran = 1;
    entry_args = (int)args;
    entry_argp_null = argp == NULL;
    return 0;
}

// Blocks on the gate, with a timeout, until main signals it
static int gate_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt timeout = TEST_WAIT_US;
    sceKernelWaitSema(gate, 1, &timeout);
    return 0;
}

// Returns whether thread is dormant
static int is_dormant(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    return sceKernelGetThreadInfo(thread, &info) == 0 && info.status == SCE_THREAD_DORMANT;
}

// A buffer for sizes up to 0x4001, so a start that copies it reads only zeros
static unsigned char big_args[0x4100];

int main(void) {
    const SceUID thread = sceKernelCreateThread("size", dormant_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, 0, NULL);
    PRINT("create the dormant thread", test_created(thread));
    SceKernelThreadInfo info = { .size = sizeof(info) };
    sceKernelGetThreadInfo(thread, &info);
    PRINT("the stack size is 0x4000", info.stackSize == 0x4000);

    gate = sceKernelCreateSema("gate", 0, 0, 1, NULL);
    PRINT("create the gate", test_created(gate));
    const SceUID waiter = test_start_thread(gate_entry);
    TEST_WAIT_FOR(test_in_wait(waiter, WAIT_TYPE_SEMA, gate));
    PRINT("the waiter is waiting on the gate", test_in_wait(waiter, WAIT_TYPE_SEMA, gate));

    // Sizes above the stack with a buffer, which no check reads
    char args[16] = { 0 };
    PRINT("start the dormant thread with size 0x80000000", sceKernelStartThread(thread, 0x80000000, args));
    PRINT("start the dormant thread with size 0xFFFFFFFF", sceKernelStartThread(thread, 0xFFFFFFFF, args));
    PRINT("start the dormant thread with size 0x4001", sceKernelStartThread(thread, 0x4001, big_args));
    PRINT("the dormant thread is still dormant", is_dormant(thread));
    PRINT("start the waiter with size 0x4001", sceKernelStartThread(waiter, 0x4001, big_args));
    PRINT("start the waiter with size 0x80000000", sceKernelStartThread(waiter, 0x80000000, args));
    PRINT("start the waiter with size 0xFFFFFFFF", sceKernelStartThread(waiter, 0xFFFFFFFF, args));
    PRINT("the waiter is still waiting on the gate", test_in_wait(waiter, WAIT_TYPE_SEMA, gate));

    // NULL argument pointers, which an implementation may not handle
    PRINT("start the dormant thread with size 0x4001 and a NULL pointer", sceKernelStartThread(thread, 0x4001, NULL));
    PRINT("the dormant thread is still dormant after that start", is_dormant(thread));
    PRINT("start the waiter with size 0x4001 and a NULL pointer", sceKernelStartThread(waiter, 0x4001, NULL));
    PRINT("the waiter is still waiting on the gate after that start", test_in_wait(waiter, WAIT_TYPE_SEMA, gate));
    PRINT("start the dormant thread with size 0x4000 and a NULL pointer", sceKernelStartThread(thread, 0x4000, NULL));
    SceUInt timeout = TEST_WAIT_US;
    PRINT("wait for the end of the dormant thread", sceKernelWaitThreadEnd(thread, NULL, &timeout));
    PRINT("the dormant thread ran", entry_ran);
    PRINT("the size the dormant thread was given", entry_args);
    PRINT("the argument pointer the dormant thread was given is NULL", entry_argp_null);

    // Unmapped argument pointers go last, since an implementation may fault on them
    PRINT("start the dormant thread with size 0x4001 and an unmapped pointer", sceKernelStartThread(thread, 0x4001, (void *)0x10));
    PRINT("the dormant thread is still dormant after the unmapped start", is_dormant(thread));
    PRINT("start the waiter with size 0x4001 and an unmapped pointer", sceKernelStartThread(waiter, 0x4001, (void *)0x10));
    PRINT("the waiter is still waiting on the gate after the unmapped start", test_in_wait(waiter, WAIT_TYPE_SEMA, gate));

    sceKernelSignalSema(gate, 1);
    SceUInt waiter_timeout = TEST_WAIT_US;
    PRINT("wait for the end of the waiter", sceKernelWaitThreadEnd(waiter, NULL, &waiter_timeout));
    sceKernelDeleteThread(waiter);
    sceKernelDeleteThread(thread);
    sceKernelDeleteSema(gate);

    test_exit();
    return 0;
}
