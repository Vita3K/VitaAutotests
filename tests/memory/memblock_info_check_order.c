// The order of the checks in sceKernelGetMemBlockInfoByAddr and sceKernelGetMemBlockInfoByRange,
// found by giving each call more than one thing to fail on. The block is 64 KiB of USER_RW. The
// info is a struct the test can write, a NULL pointer or a pointer to a kernel address
// (0x81000000), with 0x18 as its size word unless a case says otherwise. The cases:
// - an address in no block (0x1000, in the null pages) with a good info, with NULL and with a bad
//   size word, for both calls
// - the block's base with NULL, with a kernel address and with size words of 0x20, 0 and
//   0xFFFFFFFF, for both calls
// - for the range call, a size that wraps (0xFFFFFFFF from the block's base) and a range that
//   starts in the null pages and wraps, each with NULL and with a bad size word
// - for the range call, size 0 with NULL, and a range over the block's own 64 KiB with NULL
// Every case prints its result and, for the calls that were given a struct that can be written,
// whether the call changed it, as a mask of its words: bit n for word n. The struct is filled with
// a marker but for the size word.
//
// On a PS Vita TV on firmware 3.65 both calls check the address first, so an address in no block
// gives 0x80022007 (VA2PA_FAULT) whatever the info is, and the range call checks the range before
// that, so a size that wraps gives 0x80020005 (INVALID_ARGUMENT) with NULL too. Then the call reads
// the 0x18 byte struct, so a NULL pointer and a kernel address give 0x80022005 (INVALID_MEMORY_ACCESS), also when the size word
// would be wrong. A readable struct with a size word other than 0x18 gives 0x80020005 and nothing
// is written. Only a good case changes words 1 to 5.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define SIZE (64 * KIB)
#define MARKER 0xA5A5A5A5
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

typedef struct Info {
    const char *name;
    // Which struct the case passes
    enum { GOOD, NULL_INFO, KERNEL_INFO } kind;
    SceUInt32 size_word;
} Info;

static const Info safe_infos[] = {
    { "a good struct", GOOD, 0x18 },
    { "size word 0x20", GOOD, 0x20 },
    { "size word 0", GOOD, 0 },
};

static const Info bad_infos[] = {
    { "NULL", NULL_INFO, 0 },
    { "a kernel address", KERNEL_INFO, 0 },
    { "size word 0xFFFFFFFF", GOOD, 0xFFFFFFFF },
};

static SceUInt32 buffer[8];

static int changed(SceUInt32 size_word) {
    int mask = 0;
    for (int i = 0; i < 8; i++)
        if (buffer[i] != (i == 0 ? size_word : MARKER))
            mask |= 1 << i;
    return mask;
}

static void run(const char *name, void *addr, SceSize size, int by_range, const Info *info) {
    buffer[0] = info->size_word;
    for (int i = 1; i < 8; i++)
        buffer[i] = MARKER;
    SceKernelMemBlockInfo *out = (SceKernelMemBlockInfo *)buffer;
    if (info->kind == NULL_INFO)
        out = NULL;
    else if (info->kind == KERNEL_INFO)
        out = (SceKernelMemBlockInfo *)0x81000000;
    const int result = by_range ? sceKernelGetMemBlockInfoByRange(addr, size, out)
                                : sceKernelGetMemBlockInfoByAddr(addr, out);
    PRINTF(result, "%s, %s: %s", by_range ? "info by range" : "info by address", name, info->name);
    if (info->kind == GOOD)
        PRINTF(changed(info->size_word), "%s, %s: %s: the words it changed",
            by_range ? "info by range" : "info by address", name, info->name);
}

static void both(const char *name, void *addr, SceSize size, const Info *list, unsigned int count) {
    for (unsigned int i = 0; i < count; i++) {
        run(name, addr, size, 0, &list[i]);
        run(name, addr, size, 1, &list[i]);
    }
}

int main(void) {
    const SceUID block = sceKernelAllocMemBlock(
        "info check order", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, SIZE, NULL);
    void *vbase = NULL;
    sceKernelGetMemBlockBase(block, &vbase);
    char *base = vbase;

    // The readable structs first, then the NULL, kernel and huge size cases, so a crash on one of
    // them keeps the results above it
    both("an address in no block", (void *)0x1000, 0x1000, safe_infos, COUNT(safe_infos));
    both("the block's base", base, 0x1000, safe_infos, COUNT(safe_infos));
    run("the whole block", base, SIZE, 1, &safe_infos[0]);
    both("an address in no block", (void *)0x1000, 0x1000, bad_infos, COUNT(bad_infos));
    both("the block's base", base, 0x1000, bad_infos, COUNT(bad_infos));
    run("the block's base, size 0", base, 0, 1, &bad_infos[0]);
    run("the whole block", base, SIZE, 1, &bad_infos[0]);

    // The range call alone, with the sizes that fail the probe before the info is read
    for (unsigned int i = 0; i < COUNT(safe_infos); i++) {
        run("the block's base, wrapping", base, 0xFFFFFFFF, 1, &safe_infos[i]);
        run("the null pages, wrapping", (void *)0x1000, 0xFFFFF000, 1, &safe_infos[i]);
    }
    for (unsigned int i = 0; i < COUNT(bad_infos); i++) {
        run("the block's base, wrapping", base, 0xFFFFFFFF, 1, &bad_infos[i]);
        run("the null pages, wrapping", (void *)0x1000, 0xFFFFF000, 1, &bad_infos[i]);
    }

    PRINT("free", sceKernelFreeMemBlock(block));
    test_exit();
    return 0;
}
