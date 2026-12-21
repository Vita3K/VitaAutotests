// What sceKernelCancelRWLock does when one of its two count pointers can't be written. The first
// count pointer is the read count and the second is the write count. Each case has two readers
// waiting behind a write lock that the main thread holds. The unwritable pointer is the base of a
// 64 KiB block. The test frees the block and verifies that no block maps the base before the
// call. The app never reads or writes that address. The cases:
// - the second count pointer can't be written, and the read count is printed after the call
// - the first count pointer can't be written, and the write count and both readers' results are
//   printed after the call
// After each cancel the main thread unlocks its write lock and deletes the lock.
//
// On a PS Vita TV on firmware 3.65 both cancels give 0x80022005 (INVALID_MEMORY_ACCESS). With the
// second pointer unwritable the read count is still written, as 2. With the first pointer
// unwritable the write count keeps its 0xDEAD preset, and both readers end with 0x80028007
// (WAIT_CANCEL). In both cases the main thread's write unlock after the cancel gives 0x800281E4
// (RW_LOCK_NOT_OWNED).
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define KIB 0x400
#define READERS 2
#define NOT_DONE 0xDEAD

static SceUID rwlock;
static int reader_result[READERS];

// Takes the lock as a reader, with a timeout as a backstop, and records the result
static int reader(SceSize args, void *argp) {
    (void)args;
    const int i = *(const int *)argp;
    SceUInt32 timeout = TEST_WAIT_US;
    reader_result[i] = sceKernelLockReadRWLock(rwlock, &timeout);
    return 0;
}

// Allocates a block and frees it, and returns its base, which is in no block until the next allocation
static void *unmapped(void) {
    const SceUID block
        = sceKernelAllocMemBlock("unmapped counts", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 64 * KIB, NULL);
    if (block < 0)
        return NULL;

    void *base = NULL;
    const int lookup = sceKernelGetMemBlockBase(block, &base);
    const int freed = sceKernelFreeMemBlock(block);
    if (lookup < 0 || !base || freed < 0 || sceKernelFindMemBlockByAddr(base, 0) >= 0)
        return NULL;
    return base;
}

// Creates the lock and write locks it, with a timeout as a backstop, so the readers have to queue
static void create_locked(const char *name) {
    rwlock = sceKernelCreateRWLock(name, 0, NULL);
    PRINTF(test_created(rwlock), "create the lock for %s", name);
    SceUInt32 timeout = TEST_WAIT_US;
    sceKernelLockWriteRWLock(rwlock, &timeout);
}

// Starts the readers one at a time, and waits until each one is in a read wait on the lock
static void start_readers(SceUID threads[READERS]) {
    for (int i = 0; i < READERS; i++) {
        reader_result[i] = NOT_DONE;
        threads[i] = test_start_thread_arg(reader, i);
        TEST_WAIT_FOR(test_in_wait(threads[i], WAIT_TYPE_RW_LOCK, rwlock));
    }
}

// Waits for each reader to end, which their timeouts make happen at the latest, and deletes it
static void join_readers(SceUID threads[READERS]) {
    for (int i = 0; i < READERS; i++)
        test_join_thread(threads[i]);
}

// Cancels with an unwritable first count pointer, and prints the write count that follows it
static void first_count_fault(void) {
    create_locked("first count");
    SceUID threads[READERS];
    start_readers(threads);

    SceUInt32 writers = NOT_DONE;
    SceUInt32 *base = unmapped();
    if (!base) {
        test_skip_late("could not verify that the count address is unmapped");
        return;
    }
    PRINT("cancel with an unwritable first count",
        sceKernelCancelRWLock(rwlock, base, &writers, 0));
    PRINT("the write count after an unwritable first count", writers);
    join_readers(threads);
    for (int i = 0; i < READERS; i++)
        PRINTF(reader_result[i], "reader %d after an unwritable first count", i + 1);
    PRINT("write unlock after an unwritable first count", sceKernelUnlockWriteRWLock(rwlock));
    PRINT("delete the lock after an unwritable first count", sceKernelDeleteRWLock(rwlock));
}

// Cancels with an unwritable second count pointer, and prints the read count that precedes it
static void second_count_fault(void) {
    create_locked("second count");
    SceUID threads[READERS];
    start_readers(threads);

    SceUInt32 readers = NOT_DONE;
    SceUInt32 *base = unmapped();
    if (!base) {
        test_skip_late("could not verify that the count address is unmapped");
        return;
    }
    PRINT("cancel with an unwritable second count",
        sceKernelCancelRWLock(rwlock, &readers, base, 0));
    PRINT("the read count after an unwritable second count", readers);
    join_readers(threads);
    PRINT("write unlock after an unwritable second count", sceKernelUnlockWriteRWLock(rwlock));
    PRINT("delete the lock after an unwritable second count", sceKernelDeleteRWLock(rwlock));
}

int main(void) {
    // Both cases pass an unmapped pointer, which an implementation that writes it can crash on, so they go last
    second_count_fault();
    first_count_fault();

    test_exit();
    return 0;
}
