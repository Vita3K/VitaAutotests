// The attr word of the info calls called directly through a UID an open gave, when the size word of
// the info ends before the attr word. For a semaphore, event flag, mutex, reader/writer lock,
// message pipe and simple event, each made openable and opened by its name, the block is the struct
// size and the size word is 8. The info is filled with 0 past the size word, so a bit the call sets
// in the attr word shows. The cases, through the creating UID and through the opened UID:
// - the result
// - the id word, which is whether it holds the UID the call was made with
// - the attr word, at offset 0x28
// The test first prints how each object was made and opened.
//
// On a PS Vita TV on firmware 3.65 every call gives 0 and writes the UID it was made with. The attr
// word stays 0 through the creating UID and reads 0x00080000 through the opened UID, so the opened
// bit is set in the attr word whatever the size word.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>

#include "syscalls.h"
#include "test.h"
#include "threadmgr_extra.h"

#define NAME "OpenedAttr"
#define KINDS 6
#define BUF_SIZE 0x100
#define ATTR_OFFSET 0x28

typedef SceInt32 (*InfoBlockCall)(SceUID id, void *info, const InfoSizeBlock *block);

typedef struct Kind {
    const char *name;
    InfoBlockCall call;
    SceSize size;
} Kind;

static const Kind kinds[KINDS] = {
    { "semaphore", syscall_get_sema_info, 0x3C },
    { "event flag", syscall_get_event_flag_info, 0x38 },
    { "mutex", syscall_get_mutex_info, 0x40 },
    { "rwlock", syscall_get_rwlock_info, 0x3C },
    { "message pipe", syscall_get_msgpipe_info, 0x3C },
    { "simple event", syscall_get_event_info, 0x40 },
};

static SceUID create(int kind) {
    const SceUInt32 attr = SCE_KERNEL_ATTR_OPENABLE;
    switch (kind) {
    case 0: return sceKernelCreateSema(NAME, attr, 0, 16, NULL);
    case 1: return sceKernelCreateEventFlag(NAME, attr, 0, NULL);
    case 2: return sceKernelCreateMutex(NAME, attr, 0, NULL);
    case 3: return sceKernelCreateRWLock(NAME, attr, NULL);
    case 4: return sceKernelCreateMsgPipe(NAME, MSG_PIPE_TYPE_USER, attr, 4096, NULL);
    default: return sceKernelCreateSimpleEvent(NAME, attr, 0, NULL);
    }
}

static SceUID open(int kind) {
    switch (kind) {
    case 0: return sceKernelOpenSema(NAME);
    case 1: return sceKernelOpenEventFlag(NAME);
    case 2: return sceKernelOpenMutex(NAME);
    case 3: return sceKernelOpenRWLock(NAME);
    case 4: return sceKernelOpenMsgPipe(NAME);
    default: return sceKernelOpenSimpleEvent(NAME);
    }
}

static void close(int kind, SceUID id) {
    switch (kind) {
    case 0: sceKernelCloseSema(id); break;
    case 1: sceKernelCloseEventFlag(id); break;
    case 2: sceKernelCloseMutex(id); break;
    case 3: sceKernelCloseRWLock(id); break;
    case 4: sceKernelCloseMsgPipe(id); break;
    default: sceKernelCloseSimpleEvent(id); break;
    }
}

static void delete(int kind, SceUID id) {
    switch (kind) {
    case 0: sceKernelDeleteSema(id); break;
    case 1: sceKernelDeleteEventFlag(id); break;
    case 2: sceKernelDeleteMutex(id); break;
    case 3: sceKernelDeleteRWLock(id); break;
    case 4: sceKernelDeleteMsgPipe(id); break;
    default: sceKernelDeleteSimpleEvent(id); break;
    }
}

typedef struct Probe {
    int ret;
    int id_is_the_uid;
    SceUInt32 attr;
} Probe;

static unsigned char buffer[BUF_SIZE] __attribute__((aligned(8)));

// Calls the info call of the kind on id with a size word of 8 and the rest of the info 0
static Probe probe(const Kind *kind, SceUID id) {
    const SceSize size = 8;
    const InfoSizeBlock block = { kind->size, 0 };
    sceClibMemset(buffer, 0, sizeof(buffer));
    sceClibMemcpy(buffer, &size, sizeof(size));
    Probe p = { .ret = kind->call(id, buffer, &block) };
    SceUID written;
    sceClibMemcpy(&written, buffer + 4, sizeof(written));
    p.id_is_the_uid = written == id;
    sceClibMemcpy(&p.attr, buffer + ATTR_OFFSET, sizeof(p.attr));
    return p;
}

static int created[KINDS];
static int opened[KINDS];
static Probe through_created[KINDS];
static Probe through_opened[KINDS];

int main(void) {
    // Every case measures first and prints after all of them, so no print runs between two calls
    for (int i = 0; i < KINDS; i++) {
        const SceUID id = create(i);
        created[i] = test_created(id);
        const SceUID other = id < 0 ? id : open(i);
        opened[i] = test_created(other);
        if (other >= 0) {
            through_created[i] = probe(&kinds[i], id);
            through_opened[i] = probe(&kinds[i], other);
            close(i, other);
        }
        if (id >= 0)
            delete(i, id);
    }

    for (int i = 0; i < KINDS; i++) {
        PRINTF(created[i], "%s: create an openable object", kinds[i].name);
        PRINTF(opened[i], "%s: open it by its name", kinds[i].name);
        if (opened[i] < 0)
            continue;
        PRINTF(through_created[i].ret, "%s through the creating UID", kinds[i].name);
        PRINTF(through_created[i].id_is_the_uid, "%s through the creating UID: the id word is the UID", kinds[i].name);
        PRINTF(through_created[i].attr, "%s through the creating UID: the attr word", kinds[i].name);
        PRINTF(through_opened[i].ret, "%s through the opened UID", kinds[i].name);
        PRINTF(through_opened[i].id_is_the_uid, "%s through the opened UID: the id word is the UID", kinds[i].name);
        PRINTF(through_opened[i].attr, "%s through the opened UID: the attr word", kinds[i].name);
    }

    test_exit();
    return 0;
}
