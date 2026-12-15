// The last word of the option struct that sceKernelAllocMemBlock takes from an app. Each case makes
// a 4 KiB USER_RW block with one option struct, prints the result, and for a block that is made,
// whether it is a plain block: 4 KiB mapped, the USER_RW type, at a 4 KiB aligned base. A made
// block is freed at once. The cases:
// - option size 0x40 with the last word at 1, 2 and 3
// - option size 0x40 with the last word at 4
// - option size 0x3C with the last word at 4, where that word lies past the option size
//
// On a PS Vita TV on firmware 3.65 the values 1, 2 and 3 each make a plain block. The value 4 gives
// 0x80020005 (INVALID_ARGUMENT). With the option size 0x3C the value 4 is past the size and a plain
// block is made.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400

// The option struct, with the last word at reserved[9]
typedef struct Opt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUID uidBaseBlock;
    const char *strBaseBlockName;
    SceUInt32 flags;
    SceUInt32 reserved[10];
} Opt;

// Whether block is a plain 4 KiB USER_RW block
static int is_plain(SceUID block) {
    void *base = NULL;
    if (sceKernelGetMemBlockBase(block, &base) < 0)
        return 0;
    SceKernelMemBlockInfo info = { .size = sizeof(info) };
    if (sceKernelGetMemBlockInfoByAddr(base, &info) < 0)
        return 0;
    return info.mappedBase == base && info.mappedSize == 4 * KIB && info.type == SCE_KERNEL_MEMBLOCK_TYPE_USER_RW
        && (SceUIntPtr)base % (4 * KIB) == 0;
}

// Allocates with the option size and the last word, and prints the result and whether the block is plain
static void try_word(const char *label, SceSize size, SceUInt32 last_word) {
    Opt opt;
    sceClibMemset(&opt, 0, sizeof(opt));
    opt.size = size;
    opt.reserved[9] = last_word;
    const SceUID block = sceKernelAllocMemBlock("ext15", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, (SceKernelAllocMemBlockOpt *)&opt);
    PRINTF(test_created(block), "%s", label);
    if (block >= 0) {
        PRINTF(is_plain(block), "%s: a plain block", label);
        sceKernelFreeMemBlock(block);
    }
}

int main(void) {
    try_word("size 0x40, last word 1", 0x40, 1);
    try_word("size 0x40, last word 2", 0x40, 2);
    try_word("size 0x40, last word 3", 0x40, 3);
    try_word("size 0x40, last word 4", 0x40, 4);
    try_word("size 0x3C, last word 4", 0x3C, 4);
    test_exit();
    return 0;
}
