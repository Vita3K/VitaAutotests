// The order of the copy of the info and the UID lookup in the callback, reader/writer lock, message
// pipe and lightweight mutex by id info calls. The size word is the struct size and only 0x10 bytes
// are mapped at the info, the last 0x10 bytes of a 4 KiB block with no page mapped after it. The
// cases, for the first three calls, an id of no object and a live object, and for the lightweight
// mutex call, an id of no object, the UID of a deleted lightweight mutex and the UID of a live one.
// The test first prints how the objects were made. It ends with test_skip() if none of 16 4 KiB
// blocks has nothing mapped after it.
//
// On a PS Vita TV on firmware 3.65 every call gives 0x80022005, on an id of no object, on a deleted
// lightweight mutex and on a live object, so the info is copied in before the id is looked up.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "syscalls.h"
#include "test.h"
#include "threadmgr_extra.h"

#define NO_OBJECT 0x12345
#define MAPPED 9
#define SETUP 8

typedef struct InfoCall {
    const char *name;
    SceInt32 (*call)(SceUID id, void *info);
    SceSize size;
} InfoCall;

static SceInt32 callback_info(SceUID id, void *info) { return sceKernelGetCallbackInfo(id, info); }
static SceInt32 rwlock_info(SceUID id, void *info) { return sceKernelGetRWLockInfo(id, info); }
static SceInt32 msgpipe_info(SceUID id, void *info) { return sceKernelGetMsgPipeInfo(id, info); }
static SceInt32 lw_mutex_info(SceUID id, void *info) { return sceKernelGetLwMutexInfoById(id, info); }

static const InfoCall calls[] = {
    { "callback", callback_info, sizeof(CallbackInfo) },
    { "reader/writer lock", rwlock_info, sizeof(SceKernelRWLockInfo) },
    { "message pipe", msgpipe_info, sizeof(SceKernelMppInfo) },
};

static int callback(int notify_id, int notify_count, int notify_arg, void *common) {
    (void)notify_id;
    (void)notify_count;
    (void)notify_arg;
    (void)common;
    return 0;
}

// Sets the size word at info to the size of the call, then calls it
static int mapped_call(const InfoCall *c, SceUID id, char *info) {
    sceClibMemcpy(info, &c->size, sizeof(c->size));
    return c->call(id, info);
}

// Tells if any memory block or other mapping holds addr, by both lookups
static int is_mapped(void *addr) {
    SceKernelMemBlockInfo info;
    info.size = sizeof(info);
    return sceKernelFindMemBlockByAddr(addr, 0) >= 0 || sceKernelGetMemBlockInfoByAddr(addr, &info) >= 0;
}

int main(void) {
    SceUID objects[3];
    objects[0] = sceKernelCreateCallback("info order", 0, callback, NULL);
    objects[1] = sceKernelCreateRWLock("info order", 0, NULL);
    objects[2] = sceKernelCreateMsgPipe("info order", MSG_PIPE_TYPE_USER, 0, 16, NULL);

    // Lightweight mutex UIDs, one live and one deleted
    static SceKernelLwMutexWork lw_live_work, lw_gone_work;
    int setup[SETUP];
    setup[0] = sceKernelCreateLwMutex(&lw_live_work, "info order", 0, 0, NULL);
    LwMutexInfo lw_info = { .size = sizeof(lw_info) };
    setup[1] = sceKernelGetLwMutexInfo(&lw_live_work, &lw_info);
    const SceUID lw_live = lw_info.uid;
    setup[2] = sceKernelCreateLwMutex(&lw_gone_work, "info gone", 0, 0, NULL);
    lw_info.size = sizeof(lw_info);
    setup[3] = sceKernelGetLwMutexInfo(&lw_gone_work, &lw_info);
    const SceUID lw_gone = lw_info.uid;
    setup[4] = sceKernelDeleteLwMutex(&lw_gone_work);
    for (int i = 0; i < 3; i++)
        setup[5 + i] = test_created(objects[i]);

    // Pages are placed where the allocator likes, so take the first one with no page mapped after it
    SceUID blocks[16];
    SceUID block = -1;
    SceUID alloc_error = 0;
    char *page = NULL;
    int count = 0;
    while (count < 16 && block < 0) {
        blocks[count] = sceKernelAllocMemBlock("page", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x1000, NULL);
        if (blocks[count] < 0) {
            alloc_error = blocks[count];
            break;
        }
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

    int mapped[MAPPED] = { 0 };
    const int have_page = block >= 0;
    if (have_page) {
        // Only 0x10 bytes are mapped at the info
        char *const info = page + 0x1000 - 0x10;
        sceClibMemset(page, 0, 0x1000);
        const InfoCall lw = { "lightweight mutex", lw_mutex_info, sizeof(LwMutexInfo) };
        const InfoCall *const which[MAPPED] = { &calls[0], &calls[0], &calls[1], &calls[1], &calls[2], &calls[2], &lw, &lw, &lw };
        const SceUID ids[MAPPED] = { NO_OBJECT, objects[0], NO_OBJECT, objects[1], NO_OBJECT, objects[2], NO_OBJECT, lw_gone, lw_live };
        for (int i = 0; i < MAPPED; i++)
            mapped[i] = mapped_call(which[i], ids[i], info);
        sceKernelFreeMemBlock(block);
    }

    // Free what is made
    sceKernelDeleteLwMutex(&lw_live_work);
    sceKernelDeleteCallback(objects[0]);
    sceKernelDeleteRWLock(objects[1]);
    sceKernelDeleteMsgPipe(objects[2]);

    static const char *const mapped_names[MAPPED] = {
        "callback, an id of no object, 0x10 bytes mapped",
        "callback, a live callback, 0x10 bytes mapped",
        "reader/writer lock, an id of no object, 0x10 bytes mapped",
        "reader/writer lock, a live rwlock, 0x10 bytes mapped",
        "message pipe, an id of no object, 0x10 bytes mapped",
        "message pipe, a live message pipe, 0x10 bytes mapped",
        "lightweight mutex by id, an id of no object, 0x10 bytes mapped",
        "lightweight mutex by id, a deleted lightweight mutex, 0x10 bytes mapped",
        "lightweight mutex by id, a live lightweight mutex, 0x10 bytes mapped",
    };
    static const char *const setup_names[SETUP] = {
        "create the live lightweight mutex",
        "the live lightweight mutex's info",
        "create the lightweight mutex to delete",
        "the info of the lightweight mutex to delete",
        "delete it",
        "create the callback",
        "create the reader/writer lock",
        "create the message pipe",
    };
    if (!have_page && alloc_error == 0) {
        test_skip("no 4 KiB block has nothing mapped after it");
        return 0;
    }
    for (int i = 0; i < SETUP; i++)
        PRINTF(setup[i], "%s", setup_names[i]);
    if (!have_page) {
        PRINT("allocate a 4 KiB block", alloc_error);
        test_exit();
        return 0;
    }
    for (int i = 0; i < MAPPED; i++)
        PRINTF(mapped[i], "%s", mapped_names[i]);

    test_exit();
    return 0;
}
