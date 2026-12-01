// Info calls given a size word and a struct at other distances from the end of a memory block than
// in out_past_block_end, to see how many bytes a call needs mapped and whether it looks up its
// object before it checks them. The block is found as in out_past_block_end
// (common/block_past_end.h). Before each case the test sets the last 0x100 bytes of the block to a
// marker word, the size word at the pointer, calls and prints the result and a mask of the words
// from the pointer on that the call changed: bit n for word n. Every object a case needs is made
// before the blocks. The cases, in this order:
// - a semaphore's info with a size word of 0x30 and room for exactly 0x30 bytes, then 4 bytes
//   less, so a call that needs the whole 0x3C byte struct fails both and one that goes by the size
//   word passes the first
// - the info of a deleted semaphore with a size word of 0x3C and room for it, then with only 0x10
//   bytes before the end
// - the lightweight condition variable info by UID with a size word of 0x34 and room for exactly
//   0x34 bytes, and by work area with a size word of 0x38 and of 0x34 with 0x34 bytes before the
//   end
// The app itself never touches the addresses after the block.
//
// On a PS Vita TV on firmware 3.65 an info call needs exactly its size word's bytes mapped: the
// semaphore info with a size word of 0x30 passes with room for 0x30 bytes and writes the 12 words
// (mask 0xFFF, since the size word is rewritten to 0x3C), and fails with 0x80022005
// (INVALID_MEMORY_ACCESS) writing nothing 4 bytes short of it. The info of a deleted semaphore
// reads its struct before it looks the object up, so it fails with 0x80028101 (UNKNOWN_SEMA_ID)
// with room for the struct and with 0x80022005 with 0x10 bytes before the end, writing nothing
// either time. The lightweight condition variable info by UID passes with a size word of 0x34 and
// room for 0x34 bytes (mask 0x1FFF), while the info by work area fails with 0x80022005 and writes
// nothing with only 0x34 bytes of room, whatever its size word says, since it needs 0x38.
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "block_past_end.h"
#include "test.h"
#include "threadmgr_extra.h"

#define MARKER 0xA5
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

enum Call {
    SEMA_INFO,
    DELETED_SEMA_INFO,
    LW_COND_INFO,
    LW_COND_INFO_BY_ID,
};

typedef struct Case {
    const char *name;
    enum Call call;
    // How many bytes before the end of the block the pointer is
    unsigned int back;
    SceUInt32 size;
} Case;

static const Case cases[] = {
    { "semaphore info of size 0x30, 0x30 bytes before the end", SEMA_INFO, 0x30, 0x30 },
    { "semaphore info of size 0x30, 0x2C bytes before the end", SEMA_INFO, 0x2C, 0x30 },

    { "deleted semaphore info, all of it fits", DELETED_SEMA_INFO, 0x3C, 0x3C },
    { "deleted semaphore info, 0x10 bytes before the end", DELETED_SEMA_INFO, 0x10, 0x3C },

    { "lightweight condition variable info by UID of size 0x34, 0x34 bytes before the end", LW_COND_INFO_BY_ID, 0x34, 0x34 },
    { "lightweight condition variable info of size 0x38, 0x34 bytes before the end", LW_COND_INFO, 0x34, 0x38 },
    { "lightweight condition variable info of size 0x34, 0x34 bytes before the end", LW_COND_INFO, 0x34, 0x34 },
};

static SceUID sema, deleted_sema, lw_cond_id;
static SceKernelLwMutexWork lw_mutex;
static SceKernelLwCondWork lw_cond;

static int call(enum Call c, void *out) {
    switch (c) {
    case SEMA_INFO: return sceKernelGetSemaInfo(sema, out);
    case DELETED_SEMA_INFO: return sceKernelGetSemaInfo(deleted_sema, out);
    case LW_COND_INFO: return sceKernelGetLwCondInfo(&lw_cond, out);
    case LW_COND_INFO_BY_ID: return sceKernelGetLwCondInfoById(lw_cond_id, out);
    }
    return -1;
}

static void run_case(const Case *test) {
    past_end_fill(MARKER);
    char *const out = past_end_end() - test->back;
    *(SceUInt32 *)out = test->size;
    const int result = call(test->call, out);
    PRINTF(result, "%s", test->name);

    const SceUInt32 marker_word = 0xA5A5A5A5;
    int mask = 0;
    for (unsigned int i = 0; i < test->back / 4; i++) {
        const SceUInt32 before = i == 0 ? test->size : marker_word;
        if (((SceUInt32 *)out)[i] != before)
            mask |= 1 << i;
    }
    PRINTF(mask, "%s: the words it changed", test->name);
}

static void make_objects(void) {
    sema = sceKernelCreateSema("past end", 0, 0, 1, NULL);
    deleted_sema = sceKernelCreateSema("past end deleted", 0, 0, 1, NULL);
    sceKernelDeleteSema(deleted_sema);
    sceKernelCreateLwMutex(&lw_mutex, "past end", 0, 0, NULL);
    sceKernelCreateLwCond(&lw_cond, "past end", 0, &lw_mutex, NULL);
    LwCondInfo info = { .size = sizeof(info) };
    sceKernelGetLwCondInfo(&lw_cond, &info);
    lw_cond_id = info.uid;
}

static void delete_objects(void) {
    sceKernelDeleteLwCond(&lw_cond);
    sceKernelDeleteLwMutex(&lw_mutex);
    sceKernelDeleteSema(sema);
}

int main(void) {
    make_objects();
    const int found = past_end_open();
    if (found <= 0) {
        delete_objects();
        if (found == 0)
            test_skip("no block has 64 KiB in no block after it");
        else
            test_exit();
        return 0;
    }

    for (unsigned int i = 0; i < COUNT(cases); i++)
        run_case(&cases[i]);

    past_end_close();
    delete_objects();
    test_exit();
    return 0;
}
