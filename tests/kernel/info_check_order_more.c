// The order of the size check and the UID lookup in the callback, reader/writer lock and message
// pipe info calls, which info_size_before_uid does not cover: a size word of 0x100, on an id of no
// object and on a deleted id, with the result, the bytes written and the size left. The objects
// for the deleted ids print their create and delete results first. The same calls with only part
// of the info mapped are in info_check_order_mapped.
//
// On a PS Vita TV on firmware 3.65 a size word of 0x100 gives 0x8002710B for all three calls, on
// an id of no object and on a deleted id, and nothing is written.
#include <psp2/kernel/clib.h>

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

// Fills two buffers with different bytes and the size word, calls call on each, and counts the bytes
// written after the size word
static Probe probe(SceInt32 (*call)(void *info, void *arg), void *arg, SceSize size) {
    sceClibMemset(first, 0xCC, sizeof(first));
    sceClibMemset(second, 0x33, sizeof(second));
    sceClibMemcpy(first, &size, sizeof(size));
    sceClibMemcpy(second, &size, sizeof(size));
    Probe p = { .ret = call(first, arg) };
    call(second, arg);
    for (int i = sizeof(SceSize); i < BUF_SIZE; i++)
        if (first[i] != 0xCC || second[i] != 0x33)
            p.written = i + 1;
    sceClibMemcpy(&p.size_left, first, sizeof(p.size_left));
    return p;
}

static void show(const char *what, const char *id, Probe p) {
    PRINTF(p.ret, "%s, %s", what, id);
    PRINTF(p.written, "%s, %s, bytes written", what, id);
    PRINTF(p.size_left, "%s, %s, size left", what, id);
}

typedef struct InfoCall {
    const char *name;
    SceInt32 (*call)(SceUID id, void *info);
    SceSize size;
} InfoCall;

static SceInt32 callback_info(SceUID id, void *info) { return sceKernelGetCallbackInfo(id, info); }
static SceInt32 rwlock_info(SceUID id, void *info) { return sceKernelGetRWLockInfo(id, info); }
static SceInt32 msgpipe_info(SceUID id, void *info) { return sceKernelGetMsgPipeInfo(id, info); }
static const InfoCall calls[] = {
    { "callback", callback_info, sizeof(CallbackInfo) },
    { "reader/writer lock", rwlock_info, sizeof(SceKernelRWLockInfo) },
    { "message pipe", msgpipe_info, sizeof(SceKernelMppInfo) },
};

typedef struct ById {
    SceInt32 (*call)(SceUID id, void *info);
    SceUID id;
} ById;

static SceInt32 by_id(void *info, void *arg) {
    const ById *by = arg;
    return by->call(by->id, info);
}

static int callback(int notify_id, int notify_count, int notify_arg, void *common) {
    (void)notify_id;
    (void)notify_count;
    (void)notify_arg;
    (void)common;
    return 0;
}

int main(void) {
    SceUID objects[3];
    objects[0] = sceKernelCreateCallback("info order", 0, callback, NULL);
    objects[1] = sceKernelCreateRWLock("info order", 0, NULL);
    objects[2] = sceKernelCreateMsgPipe("info order", MSG_PIPE_TYPE_USER, 0, 16, NULL);
    for (int i = 0; i < 3; i++)
        PRINTF(test_created(objects[i]), "create the %s", calls[i].name);

    // Deleted ids, one per class
    SceUID gone[3];
    int gone_deleted[3];
    gone[0] = sceKernelCreateCallback("info gone", 0, callback, NULL);
    gone_deleted[0] = gone[0] < 0 ? gone[0] : sceKernelDeleteCallback(gone[0]);
    gone[1] = sceKernelCreateRWLock("info gone", 0, NULL);
    gone_deleted[1] = gone[1] < 0 ? gone[1] : sceKernelDeleteRWLock(gone[1]);
    gone[2] = sceKernelCreateMsgPipe("info gone", MSG_PIPE_TYPE_USER, 0, 16, NULL);
    gone_deleted[2] = gone[2] < 0 ? gone[2] : sceKernelDeleteMsgPipe(gone[2]);
    for (int i = 0; i < 3; i++) {
        PRINTF(test_created(gone[i]), "create the %s to delete", calls[i].name);
        PRINTF(gone_deleted[i], "delete that %s", calls[i].name);
    }

    // Size word 0x100 on an id of no object and on a deleted id
    Probe big[6];
    for (int i = 0; i < 3; i++) {
        ById unknown = { calls[i].call, NO_OBJECT };
        ById deleted = { calls[i].call, gone[i] };
        big[2 * i] = probe(by_id, &unknown, 0x100);
        big[2 * i + 1] = probe(by_id, &deleted, 0x100);
    }

    // Free what is made
    sceKernelDeleteCallback(objects[0]);
    sceKernelDeleteRWLock(objects[1]);
    sceKernelDeleteMsgPipe(objects[2]);

    show(calls[0].name, "an id of no object, size word 0x100", big[0]);
    show(calls[0].name, "a deleted id, size word 0x100", big[1]);
    show(calls[1].name, "an id of no object, size word 0x100", big[2]);
    show(calls[1].name, "a deleted id, size word 0x100", big[3]);
    show(calls[2].name, "an id of no object, size word 0x100", big[4]);
    show(calls[2].name, "a deleted id, size word 0x100", big[5]);

    test_exit();
    return 0;
}
