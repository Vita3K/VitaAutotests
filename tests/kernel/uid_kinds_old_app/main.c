// The program uid_kinds_old_app.c runs with sceAppMgrLoadExec. The build sets the version word of
// its process parameters to 0x02000081, so it runs as an app made for system software 2.00. It
// prints the rest of that test's output, see uid_kinds_old_app.c for the cases.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

// The lines go after those the launcher printed before it ran this program
char test_output_path[128] = TEST_OUTPUT_DIR "/uid_kinds_old_app.txt";
const char *test_name = "uid_kinds_old_app";

#define NAME "Old"

enum Kind { SEMA, EVENT_FLAG, MUTEX, RWLOCK, MSG_PIPE, SIMPLE_EVENT, TIMER, KIND_COUNT };
static const char *const kind_names[] = {
    "semaphore", "event flag", "mutex", "reader/writer lock", "message pipe", "simple event",
    "timer",
};

// What every info call fills, with the fields they share first
typedef union Info {
    struct {
        SceSize size;
        SceUID id;
        char name[32];
    } head;
    SceKernelSemaInfo sema;
    SceKernelEventFlagInfo flag;
    MutexInfo mutex;
    SceKernelRWLockInfo rwlock;
    SceKernelMppInfo pipe;
    EventInfo event;
    TimerInfo timer;
} Info;

static SceUID create(int kind) {
    const SceUInt32 attr = SCE_KERNEL_ATTR_OPENABLE;
    switch (kind) {
    case SEMA: return sceKernelCreateSema(NAME, attr, 0, 16, NULL);
    case EVENT_FLAG: return sceKernelCreateEventFlag(NAME, attr, 0, NULL);
    case MUTEX: return sceKernelCreateMutex(NAME, attr | SCE_KERNEL_MUTEX_ATTR_RECURSIVE, 0, NULL);
    case RWLOCK: return sceKernelCreateRWLock(NAME, attr, NULL);
    case MSG_PIPE: return sceKernelCreateMsgPipe(NAME, MSG_PIPE_TYPE_USER, attr, 4096, NULL);
    case SIMPLE_EVENT: return sceKernelCreateSimpleEvent(NAME, attr, 0, NULL);
    case TIMER: return sceKernelCreateTimer(NAME, attr, NULL);
    }
    return -1;
}

static SceUID open_object(int kind) {
    switch (kind) {
    case SEMA: return sceKernelOpenSema(NAME);
    case EVENT_FLAG: return sceKernelOpenEventFlag(NAME);
    case MUTEX: return sceKernelOpenMutex(NAME);
    case RWLOCK: return sceKernelOpenRWLock(NAME);
    case MSG_PIPE: return sceKernelOpenMsgPipe(NAME);
    case SIMPLE_EVENT: return sceKernelOpenSimpleEvent(NAME);
    case TIMER: return sceKernelOpenTimer(NAME);
    }
    return -1;
}

static int close_object(int kind, SceUID id) {
    switch (kind) {
    case SEMA: return sceKernelCloseSema(id);
    case EVENT_FLAG: return sceKernelCloseEventFlag(id);
    case MUTEX: return sceKernelCloseMutex(id);
    case RWLOCK: return sceKernelCloseRWLock(id);
    case MSG_PIPE: return sceKernelCloseMsgPipe(id);
    case SIMPLE_EVENT: return sceKernelCloseSimpleEvent(id);
    case TIMER: return sceKernelCloseTimer(id);
    }
    return -1;
}

static int delete_object(int kind, SceUID id) {
    switch (kind) {
    case SEMA: return sceKernelDeleteSema(id);
    case EVENT_FLAG: return sceKernelDeleteEventFlag(id);
    case MUTEX: return sceKernelDeleteMutex(id);
    case RWLOCK: return sceKernelDeleteRWLock(id);
    case MSG_PIPE: return sceKernelDeleteMsgPipe(id);
    case SIMPLE_EVENT: return sceKernelDeleteSimpleEvent(id);
    case TIMER: return sceKernelDeleteTimer(id);
    }
    return -1;
}

// The info call of the kind through id, which fills info and returns its result
static int info_result(int kind, SceUID id) {
    Info info;
    sceClibMemset(&info, 0, sizeof(info));
    switch (kind) {
    case SEMA:
        info.sema.size = sizeof(info.sema);
        return sceKernelGetSemaInfo(id, &info.sema);
    case EVENT_FLAG:
        info.flag.size = sizeof(info.flag);
        return sceKernelGetEventFlagInfo(id, &info.flag);
    case MUTEX:
        info.mutex.size = sizeof(info.mutex);
        return sceKernelGetMutexInfo(id, (SceKernelMutexInfo *)&info.mutex);
    case RWLOCK:
        info.rwlock.size = sizeof(info.rwlock);
        return sceKernelGetRWLockInfo(id, &info.rwlock);
    case MSG_PIPE:
        info.pipe.size = sizeof(info.pipe);
        return sceKernelGetMsgPipeInfo(id, &info.pipe);
    case SIMPLE_EVENT:
        info.event.size = sizeof(info.event);
        return sceKernelGetEventInfo(id, &info.event);
    case TIMER:
        info.timer.size = sizeof(info.timer);
        return sceKernelGetTimerInfo(id, &info.timer);
    }
    return -1;
}

// Deletes an object of the kind that a case left under its name. Nothing is printed.
static void remove_leftover(int kind) {
    const SceUID id = open_object(kind);
    if (id >= 0)
        delete_object(kind, id);
}

// Opens the name again and prints the result. If the name still finds an object, the UID it
// opened deletes it, so the next case starts with the name free.
static void open_name_again(int kind, const char *label) {
    const SceUID id = open_object(kind);
    PRINTF(test_created(id), "%s: open the name again", label);
    if (id >= 0)
        delete_object(kind, id);
}

// Object A: close the creating UID, then delete the opened UID and open the name again
static void close_creator_delete_opened(int kind) {
    const char *name = kind_names[kind];
    const SceUID creator = create(kind);
    PRINTF(test_created(creator), "%s: create an openable object", name);
    const SceUID opened = open_object(kind);
    PRINTF(test_created(opened), "%s: open it", name);

    PRINTF(close_object(kind, creator), "%s: close the creating UID", name);
    PRINTF(info_result(kind, opened), "%s: info through the opened UID after the close", name);
    PRINTF(delete_object(kind, opened), "%s: delete the opened UID", name);
    open_name_again(kind, name);
    remove_leftover(kind);
}

// Object B: delete the opened UID, then the info call through the creating UID and its close
static void delete_opened_close_creator(int kind) {
    const char *name = kind_names[kind];
    const SceUID creator = create(kind);
    PRINTF(test_created(creator), "%s: create an openable object", name);
    const SceUID opened = open_object(kind);
    PRINTF(test_created(opened), "%s: open it", name);

    PRINTF(delete_object(kind, opened), "%s: delete the opened UID", name);
    PRINTF(info_result(kind, creator), "%s: info through the creating UID after the delete", name);
    PRINTF(close_object(kind, creator), "%s: close the creating UID", name);
    remove_leftover(kind);
}

// Object C, a timer with a name of its own, since a timer deleted while it has another UID keeps
// its name taken: delete the opened UID, delete the creating UID, then close it and do the info
// call through it
static void timer_delete_both_then_close(void) {
    const char *name = "timer with both UIDs deleted";
    const SceUID creator = sceKernelCreateTimer("Old both", SCE_KERNEL_ATTR_OPENABLE, NULL);
    PRINTF(test_created(creator), "%s: create an openable object", name);
    const SceUID opened = sceKernelOpenTimer("Old both");
    PRINTF(test_created(opened), "%s: open it", name);

    PRINTF(delete_object(TIMER, opened), "%s: delete the opened UID", name);
    PRINTF(delete_object(TIMER, creator), "%s: delete the creating UID", name);
    PRINTF(close_object(TIMER, creator), "%s: close the creating UID", name);
    PRINTF(info_result(TIMER, creator), "%s: info through the creating UID after the close", name);
}

// A condition variable with the openable attribute. If the create makes one, it is opened, its
// creating UID is closed and its opened UID is deleted.
static void cond_close_creator_delete_opened(void) {
    const char *name = "condition variable";
    const SceUID mutex = sceKernelCreateMutex("Old mutex", 0, 0, NULL);
    PRINTF(test_created(mutex), "%s: create its mutex", name);
    const SceUID creator = sceKernelCreateCond("Old cond", SCE_KERNEL_ATTR_OPENABLE, mutex, NULL);
    PRINTF(test_created(creator), "%s: create an openable condition variable", name);
    if (creator >= 0) {
        const SceUID opened = sceKernelOpenCond("Old cond");
        PRINTF(test_created(opened), "%s: open it", name);
        PRINTF(sceKernelCloseCond(creator), "%s: close the creating UID", name);
        PRINTF(sceKernelDeleteCond(opened), "%s: delete the opened UID", name);
        // Removes a condition variable that the delete left, without printing
        sceKernelDeleteCond(creator);
    }
    if (mutex >= 0)
        sceKernelDeleteMutex(mutex);
}

int main(void) {
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        close_creator_delete_opened(kind);
        delete_opened_close_creator(kind);
    }
    timer_delete_both_then_close();
    cond_close_creator_delete_opened();

    test_exit();
    return 0;
}
