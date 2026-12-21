// The size block of the thread manager info calls called directly. Each call takes a block whose
// first word is the size of the user buffer copied in and out, apart from the size word in the info.
// The cases, for the semaphore, mutex, condition, event flag, simple event, callback, rwlock and
// message pipe info calls, each on a fresh live object:
// - the block is the struct size and the size word is 4
// - the block is 0x10 and the size word is the struct size
// - the block is the struct size + 4 and the size word is the struct size
// - the block is 0x10 and the size word is the struct size + 4
// Each case prints the result, the bytes written and the size left.
//
// On a PS Vita TV on firmware 3.65 a block above the struct size gives 0x8002710B and writes
// nothing. A block of 0x10 with the size word at the struct size gives 0 and writes only the 0x10
// bytes of the block. A size word of 4 gives 0 and writes the id word, 8 bytes in all. A size word
// above the struct size with a block of 0x10 gives 0x8002000B and writes nothing.
#include <psp2/kernel/clib.h>

#include "syscalls.h"
#include "test.h"
#include "threadmgr_extra.h"

#define BUF_SIZE 0x100
#define CALLS 8
#define CASES 4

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

typedef SceInt32 (*InfoBlockCall)(SceUID id, void *info, const InfoSizeBlock *block);

typedef struct BlockCase {
    InfoBlockCall call;
    SceUID id;
    InfoSizeBlock block;
} BlockCase;

static SceInt32 block_call(void *info, void *arg) {
    const BlockCase *c = arg;
    return c->call(c->id, info, &c->block);
}

// The info calls by their names and the struct size of each one
typedef struct InfoCall {
    const char *name;
    InfoBlockCall call;
    SceSize size;
} InfoCall;

static const InfoCall calls[CALLS] = {
    { "semaphore", syscall_get_sema_info, 0x3C },
    { "mutex", syscall_get_mutex_info, 0x40 },
    { "condition", syscall_get_cond_info, 0x34 },
    { "event flag", syscall_get_event_flag_info, 0x38 },
    { "simple event", syscall_get_event_info, 0x40 },
    { "callback", syscall_get_callback_info, 0x44 },
    { "rwlock", syscall_get_rwlock_info, 0x3C },
    { "message pipe", syscall_get_msgpipe_info, 0x3C },
};

static SceInt32 nop_callback(SceInt32 notify_id, SceInt32 notify_count, SceInt32 notify_arg, void *common) {
    (void)notify_id;
    (void)notify_count;
    (void)notify_arg;
    (void)common;
    return 0;
}

// Creates a live object of the kind, with a mutex for the condition in aux
static SceUID make_object(int kind, SceUID *aux) {
    switch (kind) {
    case 0:
        return sceKernelCreateSema("sema", 0, 0, 1, NULL);
    case 1:
        return sceKernelCreateMutex("mutex", 0, 0, NULL);
    case 2:
        *aux = sceKernelCreateMutex("cond mutex", 0, 0, NULL);
        return sceKernelCreateCond("cond", 0, *aux, NULL);
    case 3:
        return sceKernelCreateEventFlag("flag", 0, 0, NULL);
    case 4:
        return sceKernelCreateSimpleEvent("event", 0, 0, NULL);
    case 5:
        return sceKernelCreateCallback("callback", 0, nop_callback, NULL);
    case 6:
        return sceKernelCreateRWLock("rwlock", 0, NULL);
    default:
        return sceKernelCreateMsgPipe("pipe", MSG_PIPE_TYPE_USER, 0, 0x100, NULL);
    }
}

static void free_object(int kind, SceUID id, SceUID aux) {
    switch (kind) {
    case 0:
        sceKernelDeleteSema(id);
        break;
    case 1:
        sceKernelDeleteMutex(id);
        break;
    case 2:
        sceKernelDeleteCond(id);
        sceKernelDeleteMutex(aux);
        break;
    case 3:
        sceKernelDeleteEventFlag(id);
        break;
    case 4:
        sceKernelDeleteSimpleEvent(id);
        break;
    case 5:
        sceKernelDeleteCallback(id);
        break;
    case 6:
        sceKernelDeleteRWLock(id);
        break;
    default:
        sceKernelDeleteMsgPipe(id);
        break;
    }
}

// The block size of each case: the struct size, 0x10, the struct size + 4, then 0x10 again
static SceSize block_of(int c, SceSize s) {
    return c == 0 ? s : c == 1 ? 0x10 : c == 2 ? s + 4 : 0x10;
}

// The size word of each case: 4, the struct size, the struct size, then the struct size + 4
static SceSize word_of(int c, SceSize s) {
    return c == 0 ? 4 : c == 1 ? s : c == 2 ? s : s + 4;
}

static Probe results[CALLS][CASES];
static int made[CALLS];

int main(void) {
    // Every case measures first and prints after all of them, so no print runs between two calls
    for (int i = 0; i < CALLS; i++) {
        made[i] = 1;
        for (int c = 0; c < CASES; c++) {
            SceUID aux = 0;
            const SceUID id = make_object(i, &aux);
            if (test_created(id) < 0)
                made[i] = 0;
            BlockCase bc = { calls[i].call, id, { block_of(c, calls[i].size), 0 } };
            results[i][c] = probe(block_call, &bc, word_of(c, calls[i].size));
            free_object(i, id, aux);
        }
    }

    for (int i = 0; i < CALLS; i++) {
        PRINTF(made[i], "create the %s objects", calls[i].name);
        for (int c = 0; c < CASES; c++) {
            const unsigned block = block_of(c, calls[i].size);
            const unsigned word = word_of(c, calls[i].size);
            PRINTF(results[i][c].ret, "%s info, block 0x%X, size word 0x%X", calls[i].name, block, word);
            PRINTF(results[i][c].written, "%s info, block 0x%X, size word 0x%X, bytes written", calls[i].name, block, word);
            PRINTF(results[i][c].size_left, "%s info, block 0x%X, size word 0x%X, size left", calls[i].name, block, word);
        }
    }

    test_exit();
    return 0;
}
