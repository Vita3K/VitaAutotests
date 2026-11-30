// sceKernelFindMemBlockByAddr, sceKernelGetMemBlockInfoByAddr and sceKernelGetMemBlockInfoByRange
// given addresses and sizes at the edges of the address space, where the range check that runs
// before any block search decides. Every call gets an info struct that can be written, so only the
// address and size can fail. The cases:
// - ranges that end exactly at 2^32 or carry out of it, starting in the null pages (0x1000), in a
//   page right below the end (0xFFFFF000) and in a block, and one byte short of the end from the
//   null pages
// - the null pages, address 0, 4 and 0xFFC, with size 0 and size 1
// - addresses above the user range: 0x7FFFF000, 0x80000000, 0x81000000, 0xE0000000 and 0xFFFFF000,
//   with size 0 and for the info calls
// - a block's base and its last byte, as the reference
// Every call prints its result. The find prints 0 when it gives the block, 1 when it gives another
// UID and the error when it fails.
//
// On a PS Vita TV on firmware 3.65 a range whose end carries out of 32 bits, or lands exactly on
// 2^32, gives 0x80020005 (INVALID_ARGUMENT) to the find and to the info call by range, whatever
// the address and even for a block's own base. A range that stays below 2^32 but reaches a page
// that isn't mapped gives 0x80022007 (VA2PA_FAULT), so a size of 0xFFFFEFFF from 0x1000 gives that,
// as does every address in the null pages and every address above the user range, with size 0 and
// for the info calls. The probe runs before the search, so none of them gives 0x80024501 or
// 0x80020001.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define SIZE (64 * KIB)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

typedef struct Range {
    SceUIntPtr addr;
    SceSize size;
} Range;

static const Range ranges[] = {
    { 0x1000, 0xFFFFF000 },
    { 0x1000, 0xFFFFEFFF },
    { 0x1000, 0xFFFFFFFF },
    { 0x1000, 0xFFFFF001 },
    { 0xFFFFF000, 0x1000 },
    { 0xFFFFF000, 0x1001 },
    { 0xFFFFF000, 0 },
    { 0xFFFFF000, 1 },
    { 0xFFFFFFFF, 1 },
    { 0xFFFFFFFF, 0 },
    { 0, 0xFFFFFFFF },
    { 0, 0 },
    { 0, 1 },
    { 4, 0 },
    { 4, 1 },
    { 0xFFC, 0 },
    { 0xFFC, 4 },
    { 0x7FFFF000, 0 },
    { 0x80000000, 0 },
    { 0x80000000, 1 },
    { 0x81000000, 0 },
    { 0x81000000, 1 },
    { 0xE0000000, 0 },
};

static SceUID block;

static int find_result(SceUID found) {
    return found == block ? 0 : found < 0 ? found : 1;
}

static void check_range(const char *name, void *addr, SceSize size) {
    PRINTF(find_result(sceKernelFindMemBlockByAddr(addr, size)), "%s: find", name);
    SceKernelMemBlockInfo info = { .size = sizeof(info) };
    PRINTF(sceKernelGetMemBlockInfoByRange(addr, size, &info), "%s: info by range", name);
}

int main(void) {
    block = sceKernelAllocMemBlock("probe edges", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, SIZE, NULL);
    void *vbase = NULL;
    sceKernelGetMemBlockBase(block, &vbase);
    char *base = vbase;

    check_range("the block's base, size 0", base, 0);
    check_range("the block's last byte, size 0", base + SIZE - 1, 0);
    check_range("the block's base, the block's size", base, SIZE);
    check_range("the block's last byte, size 1", base + SIZE - 1, 1);

    for (unsigned int i = 0; i < COUNT(ranges); i++) {
        if (ranges[i].size != 0)
            continue;
        SceKernelMemBlockInfo info = { .size = sizeof(info) };
        PRINTF(sceKernelGetMemBlockInfoByAddr((void *)ranges[i].addr, &info),
            "address 0x%X: info by address", ranges[i].addr);
    }

    // The huge and wrapping ranges come last, so a crash on one of them keeps the results above
    check_range("the block's base, size 0xFFFFFFFF", base, 0xFFFFFFFF);
    // The sizes that end exactly at 2^32 and one byte before it
    check_range("the block's base, to the end of the address space", base, -(SceSize)(SceUIntPtr)base);
    check_range("the block's base, to a byte before the end", base, -(SceSize)(SceUIntPtr)base - 1);
    for (unsigned int i = 0; i < COUNT(ranges); i++) {
        char name[64];
        sceClibSnprintf(name, sizeof(name), "address 0x%X, size 0x%X", ranges[i].addr, ranges[i].size);
        check_range(name, (void *)ranges[i].addr, ranges[i].size);
    }

    PRINT("free", sceKernelFreeMemBlock(block));
    test_exit();
    return 0;
}
