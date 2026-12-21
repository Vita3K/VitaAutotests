// The info calls of threads and sync objects given a struct in memory the app can only read, for
// the lookups that fail. The memory is a block opened with sceKernelOpenMemBlock with flags 0x10,
// which maps the memory of a 64 KiB USER_RW block with ENABLE_OPEN read only. The test sets the
// struct through the original, its size word to the size of the struct and every other word to a
// marker, and sees through the read only mapping what a call wrote. The cases, for the thread,
// semaphore, mutex, event flag, condition variable, reader/writer lock, message pipe, callback,
// simple event and lightweight mutex info calls:
// - an id of no object
// - the id of an object of that kind that was deleted
// For each kind it prints whether the object was made and deleted, and for each case the result
// of the info call and whether any of the first 64 words changed.
// The results are read after every case has run, so the printing does not change what a case sees.
//
// On a PS Vita TV on firmware 3.65 every call gives 0x80022005 and no word changes, on an id of no
// object and on a deleted id. The failed copy of the struct back replaces the unknown id error.
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define KIB 0x400
#define ENABLE_OPEN 0x4000
#define MARKER 0xA5A5A5A5
#define WORDS 64
#define NO_OBJECT 0x12345

// The option struct games pass, which ends at strBaseBlockName
typedef struct AllocOpt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUInt32 reserved;
    const char *baseBlockName;
} AllocOpt;

enum Kind {
    THREAD,
    SEMA,
    MUTEX,
    EVENT_FLAG,
    COND,
    RWLOCK,
    MSG_PIPE,
    CALLBACK,
    SIMPLE_EVENT,
    LW_MUTEX,
    KIND_COUNT
};

enum Case {
    NO_OBJECT_CASE,
    DELETED_CASE,
    CASE_COUNT
};

static const char *const kind_names[] = {
    "thread", "semaphore", "mutex", "event flag", "condition variable", "reader/writer lock",
    "message pipe", "callback", "simple event", "lightweight mutex",
};

static const SceSize info_sizes[] = {
    sizeof(SceKernelThreadInfo), sizeof(SceKernelSemaInfo), sizeof(MutexInfo),
    sizeof(SceKernelEventFlagInfo), sizeof(SceKernelCondInfo), sizeof(SceKernelRWLockInfo),
    sizeof(SceKernelMppInfo), sizeof(CallbackInfo), sizeof(EventInfo), sizeof(LwMutexInfo),
};

// What one case measured: the result of the info call and whether a word changed
typedef struct Result {
    int ret;
    int changed;
} Result;

// What one kind measured: whether its object was made and deleted, and its two cases
typedef struct Row {
    SceUID made;
    int deleted;
    Result cases[CASE_COUNT];
} Row;

static volatile SceUInt32 *writable;
static void *readable;
static SceUID cond_mutex;
static SceKernelLwMutexWork lw_mutex;
static Row rows[KIND_COUNT];

static int entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0;
}

static int callback(int notify_id, int notify_count, int notify_arg, void *common) {
    (void)notify_id;
    (void)notify_count;
    (void)notify_arg;
    (void)common;
    return 0;
}

static volatile SceUInt32 *base_of(SceUID block) {
    void *base = NULL;
    sceKernelGetMemBlockBase(block, &base);
    return base;
}

// Sets the words through the writable mapping, the first to first and the rest to the marker
static void fill(SceUInt32 first) {
    writable[0] = first;
    for (int i = 1; i < WORDS; i++)
        writable[i] = MARKER;
}

// Whether any word changed from what fill set
static int changed(SceUInt32 first) {
    int any = writable[0] != first;
    for (int i = 1; i < WORDS; i++)
        any |= writable[i] != MARKER;
    return any;
}

// Makes an object of the kind and returns its UID
static SceUID make(int kind) {
    const int prio = SCE_KERNEL_DEFAULT_PRIORITY_USER;
    switch (kind) {
    case THREAD: return sceKernelCreateThread("ro no object", entry, prio, 0x4000, 0, 0, NULL);
    case SEMA: return sceKernelCreateSema("ro no object", 0, 0, 1, NULL);
    case MUTEX: return sceKernelCreateMutex("ro no object", 0, 0, NULL);
    case EVENT_FLAG: return sceKernelCreateEventFlag("ro no object", 0, 0, NULL);
    case COND:
        cond_mutex = sceKernelCreateMutex("ro no object cond", 0, 0, NULL);
        return sceKernelCreateCond("ro no object", 0, cond_mutex, NULL);
    case RWLOCK: return sceKernelCreateRWLock("ro no object", 0, NULL);
    case MSG_PIPE: return sceKernelCreateMsgPipe("ro no object", MSG_PIPE_TYPE_USER, 0, 16, NULL);
    case CALLBACK: return sceKernelCreateCallback("ro no object", 0, callback, NULL);
    case SIMPLE_EVENT: return sceKernelCreateSimpleEvent("ro no object", 0, 0, NULL);
    case LW_MUTEX: {
        const int result = sceKernelCreateLwMutex(&lw_mutex, "ro no object", 0, 0, NULL);
        LwMutexInfo info = { .size = sizeof(info) };
        if (result < 0 || sceKernelGetLwMutexInfo(&lw_mutex, &info) < 0)
            return result < 0 ? result : -1;
        return info.uid;
    }
    }
    return -1;
}

// Deletes the object of the kind with the UID, as the make of that kind created it, and returns
// the result of the delete
static int destroy(int kind, SceUID id) {
    switch (kind) {
    case THREAD: return sceKernelDeleteThread(id);
    case SEMA: return sceKernelDeleteSema(id);
    case MUTEX: return sceKernelDeleteMutex(id);
    case EVENT_FLAG: return sceKernelDeleteEventFlag(id);
    case COND: {
        const int result = sceKernelDeleteCond(id);
        const int mutex_result = sceKernelDeleteMutex(cond_mutex);
        return result < 0 ? result : mutex_result;
    }
    case RWLOCK: return sceKernelDeleteRWLock(id);
    case MSG_PIPE: return sceKernelDeleteMsgPipe(id);
    case CALLBACK: return sceKernelDeleteCallback(id);
    case SIMPLE_EVENT: return sceKernelDeleteSimpleEvent(id);
    case LW_MUTEX: return sceKernelDeleteLwMutex(&lw_mutex);
    }
    return -1;
}

static int get_info(int kind, SceUID id, void *info) {
    switch (kind) {
    case THREAD: return sceKernelGetThreadInfo(id, info);
    case SEMA: return sceKernelGetSemaInfo(id, info);
    case MUTEX: return sceKernelGetMutexInfo(id, info);
    case EVENT_FLAG: return sceKernelGetEventFlagInfo(id, info);
    case COND: return sceKernelGetCondInfo(id, info);
    case RWLOCK: return sceKernelGetRWLockInfo(id, info);
    case MSG_PIPE: return sceKernelGetMsgPipeInfo(id, info);
    case CALLBACK: return sceKernelGetCallbackInfo(id, info);
    case SIMPLE_EVENT: return sceKernelGetEventInfo(id, info);
    case LW_MUTEX: return sceKernelGetLwMutexInfoById(id, info);
    }
    return -1;
}

// Calls the info call of the kind on the id into the read only mapping, with its size word set
static Result probe(int kind, SceUID id) {
    Result result;
    fill(info_sizes[kind]);
    result.ret = get_info(kind, id, readable);
    result.changed = changed(info_sizes[kind]);
    return result;
}

static void measure(int kind) {
    rows[kind].cases[NO_OBJECT_CASE] = probe(kind, NO_OBJECT);
    const SceUID id = make(kind);
    rows[kind].made = test_created(id);
    rows[kind].deleted = id >= 0 ? destroy(kind, id) : id;
    // A deleted id is only probed when the delete worked, since a live object gives the same
    rows[kind].cases[DELETED_CASE] = probe(kind, rows[kind].deleted == 0 ? id : NO_OBJECT);
}

static void print_kind(int kind) {
    const char *name = kind_names[kind];
    const Row *row = &rows[kind];
    PRINTF(row->made, "%s: make it", name);
    PRINTF(row->deleted, "%s: delete it", name);
    PRINTF(row->cases[NO_OBJECT_CASE].ret, "%s, an id of no object: info into it", name);
    PRINTF(row->cases[NO_OBJECT_CASE].changed, "%s, an id of no object: the words changed", name);
    PRINTF(row->cases[DELETED_CASE].ret, "%s, a deleted id: info into it", name);
    PRINTF(row->cases[DELETED_CASE].changed, "%s, a deleted id: the words changed", name);
}

int main(void) {
    AllocOpt opt = { .size = sizeof(opt), .attr = ENABLE_OPEN };
    const SceUID original = sceKernelAllocMemBlock("ro no object", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
        64 * KIB, (SceKernelAllocMemBlockOpt *)&opt);
    PRINT("allocate the original", test_created(original));
    const SceUID opened = original >= 0 ? sceKernelOpenMemBlock("ro no object", 0x10) : original;
    PRINT("open it read only", test_created(opened));
    if (opened < 0) {
        if (original >= 0)
            sceKernelFreeMemBlock(original);
        test_exit();
        return 0;
    }
    writable = base_of(original);
    readable = (void *)base_of(opened);

    for (int kind = 0; kind < KIND_COUNT; kind++)
        measure(kind);

    for (int kind = 0; kind < KIND_COUNT; kind++)
        print_kind(kind);

    sceKernelCloseMemBlock(opened);
    sceKernelFreeMemBlock(original);
    test_exit();
    return 0;
}
