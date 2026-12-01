// The order of the size checks and the UID lookup in the thread manager info calls. The cases:
// - the semaphore (struct 0x3C), condition (0x34), event flag, simple event and mutex info calls
//   with a size word above the struct, on an id of no object and on a deleted one
// - _sceKernelGetThreadInfo called directly with an id of no object and a size block of 0x84, with
//   a NULL info and an id of no object, and with a size block that differs from the size word in
//   the info, both smaller and larger
// - sceKernelGetLwCondInfo and _sceKernelGetLwCondInfo with a size word of 0x39 on a work area whose
//   UID word is a semaphore, and on a live condition for comparison
// - last, the mutex and condition info calls with a size word that fits the struct but with only 0x10
//   mapped bytes at the info, on an id of no object and on a live object
//
// On a PS Vita TV on firmware 3.65 the size is checked before the UID in every info call here.
// - The semaphore, condition, event flag, simple event and mutex calls with a size word above the
//   struct give 0x8002710B on an id of no object and on a deleted one, and write nothing.
// - Thread info with an id of no object gives 0x8002710B for block 0x84, and 0x80028021 for block
//   0x80 and for block 0x20, writing nothing in all three. A NULL info gives 0x80028021 for the id
//   of no object and 0x80020006 for the calling thread.
// - Thread info on the calling thread with block 0x20 and size word 0x80 gives 0 and writes 0x20
//   bytes. With block 0x80 and size word 0x20 it also gives 0 and writes 0x20 bytes, and the size
//   word becomes 0x80. With block 0x84 and size word 0x80 it gives 0x8002710B and writes nothing.
//   The other cases leave the size word unchanged.
// - The lightweight condition info with size word 0x39 gives 0x8002000B and writes nothing, on the
//   semaphore area and on the live condition, through the libkernel call and through the syscall.
//   With size word 0x38 the semaphore area gives 0x800281C1.
// - The mutex and condition info calls with only 0x10 mapped bytes at the info give 0x80022005,
//   both on an id of no object and on a live object.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "syscalls.h"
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

static void show(const char *label, Probe p) {
    PRINTF(p.ret, "%s", label);
    PRINTF(p.written, "%s, bytes written", label);
    PRINTF(p.size_left, "%s, size left", label);
}

typedef struct InfoCall {
    const char *name;
    SceInt32 (*call)(SceUID id, void *info);
    SceSize size;
} InfoCall;

static SceInt32 sema_info(SceUID id, void *info) { return sceKernelGetSemaInfo(id, info); }
static SceInt32 cond_info(SceUID id, void *info) { return sceKernelGetCondInfo(id, info); }
static SceInt32 flag_info(SceUID id, void *info) { return sceKernelGetEventFlagInfo(id, info); }
static SceInt32 event_info(SceUID id, void *info) { return sceKernelGetEventInfo(id, info); }
static SceInt32 mutex_info(SceUID id, void *info) { return sceKernelGetMutexInfo(id, info); }

static const InfoCall calls[] = {
    { "semaphore", sema_info, 0x40 },
    { "condition", cond_info, 0x38 },
    { "event flag", flag_info, 0x100 },
    { "simple event", event_info, 0x100 },
    { "mutex", mutex_info, 0x100 },
};

typedef struct ById {
    SceInt32 (*call)(SceUID id, void *info);
    SceUID id;
} ById;

static SceInt32 by_id(void *info, void *arg) {
    const ById *by = arg;
    return by->call(by->id, info);
}

typedef struct ThreadCall {
    SceUID id;
    InfoSizeBlock block;
} ThreadCall;

static SceInt32 thread_direct(void *info, void *arg) {
    const ThreadCall *c = arg;
    return syscall_get_thread_info(c->id, info, &c->block);
}

static SceInt32 lw_cond_lib(void *info, void *arg) {
    return sceKernelGetLwCondInfo(arg, info);
}

static SceInt32 lw_cond_direct(void *info, void *arg) {
    return syscall_get_lw_cond_info(arg, info);
}

// Tells if any memory block or other mapping holds addr, by both lookups
static int is_mapped(void *addr) {
    SceKernelMemBlockInfo info;
    info.size = sizeof(info);
    return sceKernelFindMemBlockByAddr(addr, 0) >= 0 || sceKernelGetMemBlockInfoByAddr(addr, &info) >= 0;
}

int main(void) {
    SceUID mutex = sceKernelCreateMutex("mutex", 0, 0, NULL);
    SceUID objects[5] = {
        sceKernelCreateSema("sema", 0, 0, 1, NULL),
        sceKernelCreateCond("cond", 0, mutex, NULL),
        sceKernelCreateEventFlag("flag", 0, 0, NULL),
        sceKernelCreateSimpleEvent("event", 0, 0, NULL),
        0,
    };
    objects[4] = mutex;
    for (int i = 0; i < 5; i++)
        PRINTF(test_created(objects[i]), "create the %s", calls[i].name);

    // Deleted ids. The mutex stays alive for the condition, so a second mutex is deleted.
    SceUID deleted[5];
    deleted[0] = sceKernelCreateSema("sema", 0, 0, 1, NULL);
    sceKernelDeleteSema(deleted[0]);
    const SceUID cond_mutex = sceKernelCreateMutex("mutex2", 0, 0, NULL);
    deleted[1] = sceKernelCreateCond("cond", 0, cond_mutex, NULL);
    sceKernelDeleteCond(deleted[1]);
    deleted[2] = sceKernelCreateEventFlag("flag", 0, 0, NULL);
    sceKernelDeleteEventFlag(deleted[2]);
    deleted[3] = sceKernelCreateSimpleEvent("event", 0, 0, NULL);
    sceKernelDeleteSimpleEvent(deleted[3]);
    deleted[4] = sceKernelCreateMutex("mutex3", 0, 0, NULL);
    sceKernelDeleteMutex(deleted[4]);

    for (int i = 0; i < 5; i++) {
        ById unknown = { calls[i].call, NO_OBJECT };
        ById gone = { calls[i].call, deleted[i] };
        PRINTF(probe(by_id, &unknown, calls[i].size).ret, "%s info, size 0x%X, an id of no object", calls[i].name, (unsigned)calls[i].size);
        PRINTF(probe(by_id, &gone, calls[i].size).ret, "%s info, size 0x%X, a deleted id", calls[i].name, (unsigned)calls[i].size);
    }

    // The thread info syscall
    ThreadCall unknown_thread = { NO_OBJECT, { 0x84, 0 } };
    show("thread info, an id of no object, block 0x84, size word 0x84", probe(thread_direct, &unknown_thread, 0x84));
    unknown_thread.block.size = 0x80;
    show("thread info, an id of no object, block 0x80, size word 0x80", probe(thread_direct, &unknown_thread, 0x80));
    unknown_thread.block.size = 0x20;
    show("thread info, an id of no object, block 0x20, size word 0x84", probe(thread_direct, &unknown_thread, 0x84));
    ThreadCall self = { 0, { 0x20, 0 } };
    show("thread info, the calling thread, block 0x20, size word 0x80", probe(thread_direct, &self, 0x80));
    self.block.size = 0x80;
    show("thread info, the calling thread, block 0x80, size word 0x20", probe(thread_direct, &self, 0x20));
    self.block.size = 0x84;
    show("thread info, the calling thread, block 0x84, size word 0x80", probe(thread_direct, &self, 0x80));
    PRINT("thread info, an id of no object, NULL info", syscall_get_thread_info(NO_OBJECT, NULL, &unknown_thread.block));
    PRINT("thread info, the calling thread, NULL info", syscall_get_thread_info(0, NULL, &self.block));

    // The lightweight condition info with a work area whose UID word is a semaphore
    static SceKernelLwCondWork sema_area __attribute__((aligned(8)));
    sceClibMemset(&sema_area, 0, sizeof(sema_area));
    sceClibMemcpy(&sema_area, &objects[0], sizeof(objects[0]));
    static SceKernelLwMutexWork lw_mutex;
    static SceKernelLwCondWork lw_cond;
    sceKernelCreateLwMutex(&lw_mutex, "lw mutex", 0, 0, NULL);
    sceKernelCreateLwCond(&lw_cond, "lw cond", 0, &lw_mutex, NULL);
    show("lw cond info, a semaphore area, size word 0x39", probe(lw_cond_lib, &sema_area, 0x39));
    show("lw cond info, a semaphore area, size word 0x38", probe(lw_cond_lib, &sema_area, 0x38));
    show("lw cond info, a live condition, size word 0x39", probe(lw_cond_lib, &lw_cond, 0x39));
    show("lw cond syscall, a semaphore area, size word 0x39", probe(lw_cond_direct, &sema_area, 0x39));
    show("lw cond syscall, a live condition, size word 0x39", probe(lw_cond_direct, &lw_cond, 0x39));
    sceKernelDeleteLwCond(&lw_cond);
    sceKernelDeleteLwMutex(&lw_mutex);

    // Pages are placed where the allocator likes, so take the first one with no page mapped after it
    SceUID blocks[16];
    SceUID block = -1;
    char *page = NULL;
    int count = 0;
    while (count < 16 && block < 0) {
        blocks[count] = sceKernelAllocMemBlock("page", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x1000, NULL);
        if (blocks[count] < 0)
            break;
        void *base = NULL;
        sceKernelGetMemBlockBase(blocks[count], &base);
        if (!is_mapped((char *)base + 0x1000)) {
            block = blocks[count];
            page = base;
        }
        count++;
    }
    for (int i = 0; i < count; i++)
        if (blocks[i] != block)
            sceKernelFreeMemBlock(blocks[i]);
    if (block < 0) {
        PRINT("page with nothing mapped after it", -1);
        test_exit();
        return 0;
    }

    // Only 0x10 bytes are mapped at the info
    char *const info = page + 0x1000 - 0x10;
    const SceSize mutex_size = 0x40;
    const SceSize cond_size = 0x34;
    sceClibMemset(page, 0, 0x1000);
    sceClibMemcpy(info, &mutex_size, sizeof(mutex_size));
    PRINT("mutex info, an id of no object, 0x10 bytes mapped", sceKernelGetMutexInfo(NO_OBJECT, (void *)info));
    sceClibMemcpy(info, &mutex_size, sizeof(mutex_size));
    PRINT("mutex info, a live mutex, 0x10 bytes mapped", sceKernelGetMutexInfo(mutex, (void *)info));
    sceClibMemcpy(info, &cond_size, sizeof(cond_size));
    PRINT("condition info, an id of no object, 0x10 bytes mapped", sceKernelGetCondInfo(NO_OBJECT, (void *)info));
    sceClibMemcpy(info, &cond_size, sizeof(cond_size));
    PRINT("condition info, a live condition, 0x10 bytes mapped", sceKernelGetCondInfo(objects[1], (void *)info));
    sceKernelFreeMemBlock(block);

    sceKernelDeleteMutex(cond_mutex);
    sceKernelDeleteSema(objects[0]);
    sceKernelDeleteCond(objects[1]);
    sceKernelDeleteEventFlag(objects[2]);
    sceKernelDeleteSimpleEvent(objects[3]);
    sceKernelDeleteMutex(mutex);
    test_exit();
    return 0;
}
