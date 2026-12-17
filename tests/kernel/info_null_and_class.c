// The order of the NULL info check and the class check in the info calls. The cases, NULL infos
// last:
// - a valid info, with the size word set to the struct size, and the id of a live object of
//   another class: a mutex id for the semaphore call, a semaphore id for every other call
// - a NULL info with an id of no object, for the semaphore, mutex, condition, event flag, rwlock,
//   message pipe, callback, thread and simple event info calls
// - a NULL info with the id of a live object of another class, for every call but the simple
//   event call, which may fault on a NULL info with another class
//
// On a PS Vita TV on firmware 3.65 a NULL info with an id of no object gives each call's unknown id
// error. A valid info with an id of another class gives the same error and writes nothing. A NULL
// info with an id of another class gives 0x80020006 for every call tried, so the NULL check comes
// before the class check.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"
#include "threadmgr_extra.h"

#define BUF_SIZE 0x100
#define NO_OBJECT 0x12345

static unsigned char first[BUF_SIZE] __attribute__((aligned(8)));
static unsigned char second[BUF_SIZE] __attribute__((aligned(8)));

typedef struct Probe {
    int ret;
    int written;
    SceSize size_left;
} Probe;

typedef struct InfoCall {
    const char *name;
    SceInt32 (*call)(SceUID id, void *info);
    SceSize size;
    int other_is_mutex;
} InfoCall;

static SceInt32 sema_info(SceUID id, void *info) { return sceKernelGetSemaInfo(id, info); }
static SceInt32 mutex_info(SceUID id, void *info) { return sceKernelGetMutexInfo(id, info); }
static SceInt32 cond_info(SceUID id, void *info) { return sceKernelGetCondInfo(id, info); }
static SceInt32 flag_info(SceUID id, void *info) { return sceKernelGetEventFlagInfo(id, info); }
static SceInt32 rwlock_info(SceUID id, void *info) { return sceKernelGetRWLockInfo(id, info); }
static SceInt32 msgpipe_info(SceUID id, void *info) { return sceKernelGetMsgPipeInfo(id, info); }
static SceInt32 callback_info(SceUID id, void *info) { return sceKernelGetCallbackInfo(id, info); }
static SceInt32 thread_info(SceUID id, void *info) { return sceKernelGetThreadInfo(id, info); }
static SceInt32 event_info(SceUID id, void *info) { return sceKernelGetEventInfo(id, info); }

// The struct sizes are the ones the calls check the size word against
static const InfoCall calls[] = {
    { "semaphore", sema_info, 0x3C, 1 },
    { "mutex", mutex_info, 0x40, 0 },
    { "condition", cond_info, 0x34, 0 },
    { "event flag", flag_info, 0x38, 0 },
    { "rwlock", rwlock_info, 0x3C, 0 },
    { "message pipe", msgpipe_info, 0x3C, 0 },
    { "callback", callback_info, 0x44, 0 },
    { "thread", thread_info, 0x80, 0 },
    { "simple event", event_info, 0x40, 0 },
};
#define CALL_COUNT (sizeof(calls) / sizeof(calls[0]))

// Creates a live object of another class than the one the call takes
static SceUID create_other(const InfoCall *c) {
    if (c->other_is_mutex)
        return sceKernelCreateMutex("mutex", 0, 0, NULL);
    return sceKernelCreateSema("sema", 0, 0, 1, NULL);
}

static void delete_other(const InfoCall *c, SceUID id) {
    if (c->other_is_mutex) {
        sceKernelDeleteMutex(id);
    } else {
        sceKernelDeleteSema(id);
    }
}

// Fills two buffers with different bytes and the size word, calls the info call on each, and
// counts the bytes written after the size word
static Probe probe(const InfoCall *c, SceUID id) {
    sceClibMemset(first, 0xCC, sizeof(first));
    sceClibMemset(second, 0x33, sizeof(second));
    sceClibMemcpy(first, &c->size, sizeof(c->size));
    sceClibMemcpy(second, &c->size, sizeof(c->size));
    Probe p = { .ret = c->call(id, first) };
    c->call(id, second);
    for (int i = sizeof(SceSize); i < BUF_SIZE; i++)
        if (first[i] != 0xCC || second[i] != 0x33)
            p.written = i + 1;
    sceClibMemcpy(&p.size_left, first, sizeof(p.size_left));
    return p;
}

static void show(const char *name, const char *what, Probe p) {
    PRINTF(p.ret, "%s info, %s", name, what);
    PRINTF(p.written, "%s info, %s, bytes written", name, what);
    PRINTF(p.size_left, "%s info, %s, size left", name, what);
}

int main(void) {
    // A valid info with the id of a live object of another class
    for (int i = 0; i < (int)CALL_COUNT; i++) {
        const SceUID other = create_other(&calls[i]);
        if (other >= 0)
            show(calls[i].name, "a valid info, an id of another class", probe(&calls[i], other));
        delete_other(&calls[i], other);
        PRINTF(test_created(other), "%s info, create the other object", calls[i].name);
    }

    // A NULL info with an id of no object
    for (int i = 0; i < (int)CALL_COUNT; i++)
        PRINTF(calls[i].call(NO_OBJECT, NULL), "%s info, a NULL info, an id of no object", calls[i].name);

    // A NULL info with the id of a live object of another class. The simple event call is the last
    // entry and is left out.
    for (int i = 0; i < (int)CALL_COUNT - 1; i++) {
        const SceUID other = create_other(&calls[i]);
        const SceInt32 ret = calls[i].call(other, NULL);
        delete_other(&calls[i], other);
        PRINTF(ret, "%s info, a NULL info, an id of another class", calls[i].name);
    }

    test_exit();
    return 0;
}
