// Openable objects of several kinds, made after openable semaphores have filled the slots of the
// process. The test makes openable semaphores in a loop of at most 257 until one create fails,
// then runs these cases:
// - the error that stopped the fill, and whether the fill made at most 256 semaphores. The count
//   isn't printed, since the process may already hold openable objects when the test starts
// - an openable create of a mutex, event flag, reader/writer lock, message pipe, timer and simple
//   event, each result as it comes, deleting each object that was made
// - an openable condition variable on a plain mutex, the plain mutex's result, then both deleted
// - a plain mutex made while the slots are full
// Then every semaphore is deleted, and whether each delete worked is printed.
//
// On a PS Vita TV on firmware 3.65 the fill stops with 0x8002450D (UID_RL_OVERFLOW) and makes
// at most 256 semaphores, and every one of them deletes. With the slots full, the openable
// create of a mutex, event flag, reader/writer lock, message pipe, timer or simple event fails
// with that same 0x8002450D. The openable condition variable fails with 0x8002000E (ILLEGAL_ATTR)
// instead. Both plain mutexes are created, printing 0x00000000, while the slots are full.
#include "test.h"

// The most openable semaphores the test tries to make
#define LIMIT 257

static SceUID uids[LIMIT];

enum Kind { MUTEX, EVENT_FLAG, RWLOCK, MSG_PIPE, TIMER, SIMPLE_EVENT, KIND_COUNT };
static const char *const kind_names[KIND_COUNT] = {
    "mutex", "event flag", "reader/writer lock", "message pipe", "timer", "simple event",
};

// Creates a semaphore with the openable attribute and a name of its own
static SceUID create_sema(int index) {
    char name[32];
    sceClibSnprintf(name, sizeof(name), "openable cap %03d", index);
    return sceKernelCreateSema(name, SCE_KERNEL_ATTR_OPENABLE, 0, 1, NULL);
}

// Creates semaphores until one fails or the loop ends, and returns how many it made. The error of
// the failed create is written to error.
static int fill(int *error) {
    int count = 0;
    *error = 0;
    while (count < LIMIT) {
        const SceUID id = create_sema(count);
        if (id < 0) {
            *error = id;
            break;
        }
        uids[count++] = id;
    }
    return count;
}

// Deletes the semaphores fill made, and returns whether every delete worked
static int delete_all(int count) {
    int all_deleted = 1;
    for (int i = 0; i < count; i++)
        all_deleted &= sceKernelDeleteSema(uids[i]) == 0;
    return all_deleted;
}

// Creates an openable object of the kind, with a name of its own
static SceUID create_openable(int kind) {
    const SceUInt32 attr = SCE_KERNEL_ATTR_OPENABLE;
    switch (kind) {
    case MUTEX: return sceKernelCreateMutex("Cap mutex", attr, 0, NULL);
    case EVENT_FLAG: return sceKernelCreateEventFlag("Cap flag", attr, 0, NULL);
    case RWLOCK: return sceKernelCreateRWLock("Cap rwlock", attr, NULL);
    case MSG_PIPE: return sceKernelCreateMsgPipe("Cap pipe", MSG_PIPE_TYPE_USER, attr, 4096, NULL);
    case TIMER: return sceKernelCreateTimer("Cap timer", attr, NULL);
    case SIMPLE_EVENT: return sceKernelCreateSimpleEvent("Cap event", attr, 0, NULL);
    }
    return -1;
}

static int delete_kind(int kind, SceUID id) {
    switch (kind) {
    case MUTEX: return sceKernelDeleteMutex(id);
    case EVENT_FLAG: return sceKernelDeleteEventFlag(id);
    case RWLOCK: return sceKernelDeleteRWLock(id);
    case MSG_PIPE: return sceKernelDeleteMsgPipe(id);
    case TIMER: return sceKernelDeleteTimer(id);
    case SIMPLE_EVENT: return sceKernelDeleteSimpleEvent(id);
    }
    return -1;
}

int main(void) {
    int fill_error;
    const int count = fill(&fill_error);
    PRINT("openable semaphores: the error that stopped the fill", fill_error);
    PRINT("openable semaphores: the fill made at most 256", count <= 256);

    for (int kind = 0; kind < KIND_COUNT; kind++) {
        const SceUID id = create_openable(kind);
        PRINTF(test_created(id), "%s: create it openable while the slots are full", kind_names[kind]);
        if (id >= 0)
            delete_kind(kind, id);
    }

    // The condition variable needs a mutex, which is plain so that it doesn't take a slot
    const SceUID cond_mutex = sceKernelCreateMutex("Cap cond mutex", 0, 0, NULL);
    PRINT("plain mutex for the condition variable", test_created(cond_mutex));
    if (cond_mutex >= 0) {
        const SceUID cond = sceKernelCreateCond("Cap cond", SCE_KERNEL_ATTR_OPENABLE, cond_mutex, NULL);
        PRINTF(test_created(cond), "condition variable: create it openable while the slots are full");
        if (cond >= 0)
            sceKernelDeleteCond(cond);
        sceKernelDeleteMutex(cond_mutex);
    }

    const SceUID plain = sceKernelCreateMutex("Cap plain mutex", 0, 0, NULL);
    PRINT("plain mutex while the slots are full", test_created(plain));
    if (plain >= 0)
        sceKernelDeleteMutex(plain);

    PRINT("every openable semaphore deletes", delete_all(count));

    test_exit();
    return 0;
}
