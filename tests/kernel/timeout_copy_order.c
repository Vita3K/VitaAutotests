// The order of a timeout's copy in and copy out around the check of the object id, for the waits
// that take only a timeout: the mutex lock, the semaphore wait, the condition wait, the read lock
// and the write lock, each also with callbacks. Unmapped means the first page of the address space.
// Read only is a block opened with sceKernelOpenMemBlock with flags 0x10, which maps the memory of
// a 64 KiB USER_RW block with ENABLE_OPEN read only, so the test sets the timeout through the
// original. For each wait the cases are, in this order:
// - an unknown id and a live object with a timeout of 10 ms in writable memory, which time out
// - an unknown id with a read only timeout, which is read fine
// - a live object that times out with a read only timeout, so the copy out of the time left fails
// - an unknown id with an unmapped timeout
// - a live object the wait could take at once with an unmapped timeout, which also prints whether
//   the wait took the count, the lock or the read lock
// A live condition has no such state, so a thread ends its wait if the call ignores the timeout.
//
// On a PS Vita TV on firmware 3.65 the original and the read only block are created fine. With a
// writable timeout an unknown id gives its own error for each wait, 0x80028141 for the mutex lock,
// 0x80028101 for the semaphore wait, 0x800281A1 for the condition wait and 0x800281E1 for the read
// lock and the write lock. A live object that times out gives 0x80028005 and the timeout is
// written back. With a read only timeout every case gives 0x80022005, also an unknown id, and the
// timeout doesn't change. With an unmapped timeout every case gives 0x80022005 too, also an unknown
// id. The live semaphore keeps its count 1 after that, and the live mutex, read lock and write
// lock stay at 0, so none of them was taken. The condition wait with an unmapped timeout returns
// 0x80022005 as well. All of this is the same with callbacks.
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define KIB 0x400
#define ENABLE_OPEN 0x4000
#define SHORT 10000

enum Type { MUTEX, SEMA, COND, READ_LOCK, WRITE_LOCK };

typedef struct Kind {
    const char *name;
    enum Type type;
    int callbacks;
} Kind;

static const Kind kinds[] = {
    { "mutex lock", MUTEX, 0 },
    { "mutex lock with callbacks", MUTEX, 1 },
    { "semaphore wait", SEMA, 0 },
    { "semaphore wait with callbacks", SEMA, 1 },
    { "condition wait", COND, 0 },
    { "condition wait with callbacks", COND, 1 },
    { "read lock", READ_LOCK, 0 },
    { "read lock with callbacks", READ_LOCK, 1 },
    { "write lock", WRITE_LOCK, 0 },
    { "write lock with callbacks", WRITE_LOCK, 1 },
};

// The option struct games pass, which ends at strBaseBlockName
typedef struct AllocOpt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUInt32 reserved;
    const char *baseBlockName;
} AllocOpt;

static const SceUInt *const unmapped = (const SceUInt *)0x10;
static volatile SceUInt32 *writable;
static SceUInt *read_only;
static SceUID object, cond_mutex, release, watchdog_stop;
static volatile int held;

static volatile SceUInt32 *base_of(SceUID block) {
    void *base = NULL;
    sceKernelGetMemBlockBase(block, &base);
    return base;
}

static int call(const Kind *kind, SceUID id, SceUInt *timeout) {
    switch (kind->type) {
    case MUTEX:
        return kind->callbacks ? sceKernelLockMutexCB(id, 1, timeout) : sceKernelLockMutex(id, 1, timeout);
    case SEMA:
        return kind->callbacks ? sceKernelWaitSemaCB(id, 1, timeout) : sceKernelWaitSema(id, 1, timeout);
    case COND:
        return kind->callbacks ? sceKernelWaitCondCB(id, timeout) : sceKernelWaitCond(id, timeout);
    case READ_LOCK:
        return kind->callbacks ? sceKernelLockReadRWLockCB(id, timeout) : sceKernelLockReadRWLock(id, timeout);
    default:
        return kind->callbacks ? sceKernelLockWriteRWLockCB(id, timeout) : sceKernelLockWriteRWLock(id, timeout);
    }
}

// Creates the object. A semaphore has the count 1, so a wait can take it at once.
static SceUID create(const Kind *kind) {
    switch (kind->type) {
    case MUTEX:
        return sceKernelCreateMutex("timeout copy order", 0, 0, NULL);
    case SEMA:
        return sceKernelCreateSema("timeout copy order", 0, 1, 1, NULL);
    case COND:
        cond_mutex = sceKernelCreateMutex("timeout copy order cond", 0, 0, NULL);
        return sceKernelCreateCond("timeout copy order", 0, cond_mutex, NULL);
    default:
        return sceKernelCreateRWLock("timeout copy order", 0, NULL);
    }
}

static void destroy(const Kind *kind, SceUID id) {
    switch (kind->type) {
    case MUTEX:
        sceKernelDeleteMutex(id);
        break;
    case SEMA:
        sceKernelDeleteSema(id);
        break;
    case COND:
        sceKernelDeleteCond(id);
        sceKernelDeleteMutex(cond_mutex);
        break;
    default:
        sceKernelDeleteRWLock(id);
        break;
    }
}

// What the object holds that a wait that ends changes: the semaphore count, the mutex lock count
// or the lock count of the read write lock
static int state(const Kind *kind, SceUID id) {
    switch (kind->type) {
    case MUTEX: {
        MutexInfo info = { .size = sizeof(info) };
        sceKernelGetMutexInfo(id, (SceKernelMutexInfo *)&info);
        return info.currentCount;
    }
    case SEMA: {
        SceKernelSemaInfo info = { .size = sizeof(info) };
        sceKernelGetSemaInfo(id, &info);
        return info.currentCount;
    }
    case READ_LOCK:
    case WRITE_LOCK: {
        SceKernelRWLockInfo info = { .size = sizeof(info) };
        sceKernelGetRWLockInfo(id, &info);
        return info.lockCount;
    }
    default:
        return 0;
    }
}

// Takes the mutex or the write lock and keeps it until the release semaphore is signaled
static int holder_entry(SceSize args, void *argp) {
    (void)args;
    const int type = *(const int *)argp;
    if (type == MUTEX)
        sceKernelLockMutex(object, 1, NULL);
    else
        sceKernelLockWriteRWLock(object, NULL);
    held = 1;
    SceUInt timeout = TEST_WAIT_US;
    sceKernelWaitSema(release, 1, &timeout);
    if (type == MUTEX)
        sceKernelUnlockMutex(object, 1);
    else
        sceKernelUnlockWriteRWLock(object);
    return 0;
}

// Ends the wait of a condition thread whose call ignored its timeout, so the test doesn't hang
static int watchdog_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt timeout = TEST_WAIT_US;
    if (sceKernelWaitSema(watchdog_stop, 1, &timeout) < 0)
        sceKernelSignalCondAll(object);
    return 0;
}

// Makes the object one a wait can't take: a semaphore with count 0, or a mutex or write lock held by
// another thread. Returns that thread, or -1.
static SceUID block_object(const Kind *kind) {
    held = 0;
    if (kind->type == SEMA) {
        SceKernelSemaInfo info = { .size = sizeof(info) };
        sceKernelGetSemaInfo(object, &info);
        sceKernelWaitSema(object, info.currentCount, NULL);
        return -1;
    }
    if (kind->type == COND)
        return -1;
    release = sceKernelCreateSema("timeout copy order release", 0, 0, 1, NULL);
    const SceUID thread = test_start_thread_arg(holder_entry, (int)kind->type);
    TEST_WAIT_FOR(held);
    return thread;
}

static void unblock_object(SceUID holder) {
    if (holder < 0)
        return;
    sceKernelSignalSema(release, 1);
    test_join_thread(holder);
    sceKernelDeleteSema(release);
}

// Calls the wait, holding the condition's mutex for a condition
static int run(const Kind *kind, SceUID id, SceUInt *timeout) {
    if (kind->type == COND)
        sceKernelLockMutex(cond_mutex, 1, NULL);
    const int result = call(kind, id, timeout);
    if (kind->type == COND)
        sceKernelUnlockMutex(cond_mutex, 1);
    return result;
}

// A wait that times out, on an unknown id or a blocked live object
static void timing_out(const Kind *kind, SceUInt *timeout, const char *how) {
    object = create(kind);
    destroy(kind, object);
    PRINTF(run(kind, object, timeout), "%s with an unknown id and %s", kind->name, how);

    object = create(kind);
    const SceUID holder = block_object(kind);
    PRINTF(run(kind, object, timeout), "%s with a live object that times out and %s", kind->name, how);
    unblock_object(holder);
    destroy(kind, object);
}

static void writable_cases(const Kind *kind) {
    writable[0] = SHORT;
    timing_out(kind, (SceUInt *)writable, "a writable timeout");
    PRINTF(writable[0] != SHORT, "%s: the writable timeout was written back", kind->name);
}

static void read_only_cases(const Kind *kind) {
    writable[0] = SHORT;
    object = create(kind);
    destroy(kind, object);
    PRINTF(run(kind, object, read_only), "%s with an unknown id and a read only timeout", kind->name);

    object = create(kind);
    const SceUID holder = block_object(kind);
    PRINTF(run(kind, object, read_only), "%s with a live object that times out and a read only timeout", kind->name);
    unblock_object(holder);
    destroy(kind, object);
    PRINTF(writable[0] != SHORT, "%s: the read only timeout changed", kind->name);
}

static void unmapped_cases(const Kind *kind) {
    object = create(kind);
    destroy(kind, object);
    PRINTF(run(kind, object, (SceUInt *)unmapped), "%s with an unknown id and an unmapped timeout", kind->name);

    object = create(kind);
    SceUID watchdog = -1;
    if (kind->type == COND) {
        watchdog_stop = sceKernelCreateSema("timeout copy order watchdog", 0, 0, 1, NULL);
        watchdog = test_start_thread(watchdog_entry);
    }
    PRINTF(run(kind, object, (SceUInt *)unmapped), "%s with a live object and an unmapped timeout", kind->name);
    if (kind->type != COND)
        PRINTF(state(kind, object), "%s with a live object and an unmapped timeout: its count after", kind->name);
    if (watchdog >= 0) {
        sceKernelSignalSema(watchdog_stop, 1);
        test_join_thread(watchdog);
        sceKernelDeleteSema(watchdog_stop);
    }
    destroy(kind, object);
}

int main(void) {
    AllocOpt opt = { .size = sizeof(opt), .attr = ENABLE_OPEN };
    const SceUID original = sceKernelAllocMemBlock("timeout copy order", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
        64 * KIB, (SceKernelAllocMemBlockOpt *)&opt);
    PRINT("allocate the original", test_created(original));
    const SceUID opened = original >= 0 ? sceKernelOpenMemBlock("timeout copy order", 0x10) : original;
    PRINT("open it read only", test_created(opened));
    if (opened < 0) {
        if (original >= 0)
            sceKernelFreeMemBlock(original);
        test_exit();
        return 0;
    }
    writable = base_of(original);
    read_only = (SceUInt *)base_of(opened);

    const int count = sizeof(kinds) / sizeof(kinds[0]);
    for (int i = 0; i < count; i++)
        writable_cases(&kinds[i]);
    for (int i = 0; i < count; i++)
        read_only_cases(&kinds[i]);
    for (int i = 0; i < count; i++)
        unmapped_cases(&kinds[i]);

    sceKernelCloseMemBlock(opened);
    sceKernelFreeMemBlock(original);
    test_exit();
    return 0;
}
