// The size limits of the lightweight mutex and condition variable info calls. Each call is made on
// two buffers with room behind them, one prefilled with 0xCC and one with 0x33, so a byte the call
// writes differs from its marker whatever its value, and the test counts the bytes written after
// the size word. The cases:
// - sceKernelGetLwMutexInfoById with the size words 0, 4, 0x3C, 0x40 (the struct), 0x41, 0x44, 0x100
//   and 0xFFFFFFFF
// - sceKernelGetLwCondInfoById with the size words 0, 4, 0x34, 0x38 (the struct), 0x39, 0x3C, 0x100
//   and 0xFFFFFFFF
// - sceKernelGetLwCondInfo, which takes the work area instead of a UID, with the size words 0, 4,
//   0x20, 0x38, 0x39 and 0x100, and the size word it leaves behind
// - both by UID calls on the UID of a deleted object, with a size word of the struct and one byte
//   more, to see whether the size or the UID is checked first
//
// On a PS Vita TV on firmware 3.65 the by UID calls write as many bytes as the size word says up to
// their struct, so 0x3C and 0x40 write that many for the mutex and 0x34 and 0x38 for the condition
// variable. A size word of 0 or 4 gives 0 and writes nothing after the size word. A larger size
// word gives 0x8002710B (NO_MEMORY) and writes nothing. The info by work area refuses a size word
// above 0x38 with 0x8002000B, writes nothing and leaves the size word as given. With a size word of
// 0x38 or less it gives 0 and writes that many bytes but at least 8, so 0 and 4 write 8 bytes and
// 0x20 writes 0x20. A size word of 0 stays 0, and 4, 0x20 and 0x38 are left as 0x38. The size is
// checked before the UID, so a deleted object and a size word of the struct plus one gives
// 0x8002710B, while the struct size gives 0x80028181 for the mutex and 0x800281C1 for the condition
// variable.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define BUF_SIZE 0x100
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

typedef struct Probe {
    int ret;
    int written;
    SceSize size_left;
} Probe;

static SceKernelLwMutexWork lw_mutex, lw_cond_mutex;
static SceKernelLwCondWork lw_cond;

static unsigned char first[BUF_SIZE] __attribute__((aligned(8)));
static unsigned char second[BUF_SIZE] __attribute__((aligned(8)));

// Fills the two buffers, calls the function on each and counts the bytes written after the size word
static Probe probe(int (*call)(const void *what, void *info), const void *what, SceSize size) {
    sceClibMemset(first, 0xCC, sizeof(first));
    sceClibMemset(second, 0x33, sizeof(second));
    sceClibMemcpy(first, &size, sizeof(size));
    sceClibMemcpy(second, &size, sizeof(size));
    Probe p = { .ret = call(what, first) };
    call(what, second);
    for (int i = sizeof(SceSize); i < BUF_SIZE; i++)
        if (first[i] != 0xCC || second[i] != 0x33)
            p.written = i + 1;
    sceClibMemcpy(&p.size_left, first, sizeof(p.size_left));
    return p;
}

static int lw_mutex_by_id(const void *what, void *info) {
    return sceKernelGetLwMutexInfoById(*(const SceUID *)what, info);
}

static int lw_cond_by_id(const void *what, void *info) {
    return sceKernelGetLwCondInfoById(*(const SceUID *)what, info);
}

static int lw_cond_by_work(const void *what, void *info) {
    return sceKernelGetLwCondInfo((SceKernelLwCondWork *)what, info);
}

static void run(const char *name, int (*call)(const void *what, void *info), const void *what,
    const SceSize *sizes, unsigned int count) {
    for (unsigned int i = 0; i < count; i++) {
        const Probe p = probe(call, what, sizes[i]);
        PRINTF(p.ret, "%s with a size word of 0x%X", name, (unsigned)sizes[i]);
        PRINTF(p.written, "%s bytes written with a size word of 0x%X", name, (unsigned)sizes[i]);
    }
}

int main(void) {
    sceKernelCreateLwMutex(&lw_mutex, "lw limits", 0, 0, NULL);
    sceKernelCreateLwMutex(&lw_cond_mutex, "lw limits cond mutex", 0, 0, NULL);
    sceKernelCreateLwCond(&lw_cond, "lw limits cond", 0, &lw_cond_mutex, NULL);

    LwMutexInfo mutex_info = { .size = sizeof(mutex_info) };
    PRINT("lightweight mutex: info by work area", sceKernelGetLwMutexInfo(&lw_mutex, &mutex_info));
    LwCondInfo cond_info = { .size = sizeof(cond_info) };
    PRINT("lightweight condition variable: info by work area",
        sceKernelGetLwCondInfo(&lw_cond, &cond_info));
    // The UIDs are only used if both calls worked, so a failed call can't pass a later check
    const SceUID mutex_id = mutex_info.uid;
    const SceUID cond_id = cond_info.uid;

    PRINT("lightweight mutex: the info reports a UID", mutex_id > 0);
    PRINT("lightweight condition variable: the info reports a UID", cond_id > 0);

    static const SceSize mutex_sizes[] = { 0, 4, 0x3C, 0x40, 0x41, 0x44, 0x100, 0xFFFFFFFF };
    static const SceSize cond_sizes[] = { 0, 4, 0x34, 0x38, 0x39, 0x3C, 0x100, 0xFFFFFFFF };
    static const SceSize work_sizes[] = { 0, 4, 0x20, 0x38, 0x39, 0x100 };

    if (mutex_id > 0)
        run("lightweight mutex by UID", lw_mutex_by_id, &mutex_id, mutex_sizes, COUNT(mutex_sizes));
    if (cond_id > 0)
        run("lightweight condition variable by UID", lw_cond_by_id, &cond_id, cond_sizes,
            COUNT(cond_sizes));

    for (unsigned int i = 0; i < COUNT(work_sizes); i++) {
        const Probe p = probe(lw_cond_by_work, &lw_cond, work_sizes[i]);
        PRINTF(p.ret, "lightweight condition variable by work area with a size word of 0x%X",
            (unsigned)work_sizes[i]);
        PRINTF(p.written, "lightweight condition variable by work area bytes written with 0x%X",
            (unsigned)work_sizes[i]);
        PRINTF(p.size_left, "lightweight condition variable by work area size word left with 0x%X",
            (unsigned)work_sizes[i]);
    }

    sceKernelDeleteLwCond(&lw_cond);
    sceKernelDeleteLwMutex(&lw_cond_mutex);
    sceKernelDeleteLwMutex(&lw_mutex);

    // The same UIDs after the delete
    static const SceSize gone_sizes[] = { 0x40, 0x41 };
    static const SceSize gone_cond_sizes[] = { 0x38, 0x39 };
    if (mutex_id > 0)
        run("deleted lightweight mutex by UID", lw_mutex_by_id, &mutex_id, gone_sizes,
            COUNT(gone_sizes));
    if (cond_id > 0)
        run("deleted lightweight condition variable by UID", lw_cond_by_id, &cond_id,
            gone_cond_sizes, COUNT(gone_cond_sizes));

    test_exit();
    return 0;
}
