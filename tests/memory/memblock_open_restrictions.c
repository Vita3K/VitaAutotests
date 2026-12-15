// The open side of the open restrictions a block is allocated with. ENABLE_OPEN (0x4000) with
// HAS_OPEN_RESTRICTIONS (0x20) takes the flags sceKernelOpenMemBlock may use from word 5 of the
// option struct, ENABLE_OPEN alone allows 0x10 and 0x30, and HAS_OPEN_RESTRICTIONS without
// ENABLE_OPEN is refused. Words 6 to 13 are capability words, a set bit asks the opener to hold a
// capability. For each combination this prints what the allocation gives, then what opening it
// with flags 0x10, 0x30 and 0 gives (0 when the open works), closing it and freeing it. A
// capability word the opener can't satisfy and a flag the block doesn't allow are different errors,
// so the cases with both show which check comes first. An option size under 0x38 leaves word 5 out.
//
// On a PS Vita TV on firmware 3.65 a block with ENABLE_OPEN alone opens with 0x10 and 0x30, also
// with an option of size 0x14 and whatever word 5 holds. With HAS_OPEN_RESTRICTIONS an open with a
// flag word 5 doesn't have gives 0x80024B0C (ILLEGAL_MEMBLOCK_PERMISSION), also for option sizes
// 0x38 and 0x3C. A set bit in word 6 or word 13 makes the opens with 0x10 and 0x30 give 0x80010058
// (ENOSYS), also one with a flag word 5 doesn't have, and without HAS_OPEN_RESTRICTIONS those words
// change nothing. HAS_OPEN_RESTRICTIONS without ENABLE_OPEN, or with an option of size 0x14, makes
// the allocation give 0x80020005 (INVALID_ARGUMENT). An open with flags 0 gives 0x80020005.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define ENABLE_OPEN 0x4000
#define HAS_OPEN_RESTRICTIONS 0x20

typedef struct Opt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUInt32 reserved;
    const char *baseBlockName;
    SceUInt32 words[11];
} Opt;

// Allocates with the option size, attr, word 5 and one capability word (a word index of 0 gives none), then opens it
static void restricted(SceSize size, SceUInt32 attr, SceUInt32 word5, unsigned int cap_word, SceUInt32 cap_bits) {
    Opt opt;
    sceClibMemset(&opt, 0, sizeof(opt));
    opt.size = size;
    opt.attr = attr;
    opt.words[0] = word5;
    if (cap_word)
        opt.words[cap_word - 5] = cap_bits;
    char label[96];
    if (cap_word)
        sceClibSnprintf(label, sizeof(label), "size 0x%X, attr 0x%X, word 5 0x%X, word %u 0x%X", size, attr, word5, cap_word, cap_bits);
    else
        sceClibSnprintf(label, sizeof(label), "size 0x%X, attr 0x%X, word 5 0x%X", size, attr, word5);
    const SceUID block = sceKernelAllocMemBlock("restricted", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 64 * KIB, (SceKernelAllocMemBlockOpt *)&opt);
    PRINTF(test_created(block), "%s", label);
    if (block < 0)
        return;
    static const int flags[] = { 0x10, 0x30, 0 };
    for (unsigned int i = 0; i < sizeof(flags) / sizeof(flags[0]); i++) {
        const SceUID opened = sceKernelOpenMemBlock("restricted", flags[i]);
        PRINTF(test_created(opened), "%s: open with flags 0x%X", label, flags[i]);
        if (opened >= 0)
            PRINTF(sceKernelCloseMemBlock(opened), "%s: close the opened block", label);
    }
    PRINTF(sceKernelFreeMemBlock(block), "%s: free", label);
}

int main(void) {
    // ENABLE_OPEN alone allows both
    restricted(0x14, ENABLE_OPEN, 0, 0, 0);
    // The same through an option size that holds word 5, which no attr bit makes used
    restricted(0x40, ENABLE_OPEN, 0, 0, 0);
    restricted(0x40, ENABLE_OPEN, 0x10, 0, 0);
    // HAS_OPEN_RESTRICTIONS with each word 5
    restricted(0x40, ENABLE_OPEN | HAS_OPEN_RESTRICTIONS, 0x30, 0, 0);
    restricted(0x40, ENABLE_OPEN | HAS_OPEN_RESTRICTIONS, 0x10, 0, 0);
    restricted(0x40, ENABLE_OPEN | HAS_OPEN_RESTRICTIONS, 0, 0, 0);
    // Other values of word 5
    restricted(0x40, ENABLE_OPEN | HAS_OPEN_RESTRICTIONS, 0x20, 0, 0);
    restricted(0x40, ENABLE_OPEN | HAS_OPEN_RESTRICTIONS, 0x3F, 0, 0);
    // The smaller option sizes that take word 5
    restricted(0x38, ENABLE_OPEN | HAS_OPEN_RESTRICTIONS, 0x10, 0, 0);
    restricted(0x3C, ENABLE_OPEN | HAS_OPEN_RESTRICTIONS, 0x10, 0, 0);
    // An option size without word 5 and HAS_OPEN_RESTRICTIONS
    restricted(0x14, ENABLE_OPEN | HAS_OPEN_RESTRICTIONS, 0, 0, 0);
    // HAS_OPEN_RESTRICTIONS without ENABLE_OPEN
    restricted(0x40, HAS_OPEN_RESTRICTIONS, 0x30, 0, 0);
    restricted(0x40, HAS_OPEN_RESTRICTIONS, 0, 0, 0);
    // A capability word with a low bit and a high bit, in the first and the last capability word
    restricted(0x40, ENABLE_OPEN | HAS_OPEN_RESTRICTIONS, 0x30, 6, 0x1);
    restricted(0x40, ENABLE_OPEN | HAS_OPEN_RESTRICTIONS, 0x30, 6, 0x80000000);
    restricted(0x40, ENABLE_OPEN | HAS_OPEN_RESTRICTIONS, 0x30, 13, 0x1);
    // A capability word next to a flag the block doesn't allow
    restricted(0x40, ENABLE_OPEN | HAS_OPEN_RESTRICTIONS, 0x10, 6, 0x1);
    restricted(0x40, ENABLE_OPEN | HAS_OPEN_RESTRICTIONS, 0, 6, 0x1);
    // A capability word without HAS_OPEN_RESTRICTIONS
    restricted(0x40, ENABLE_OPEN, 0x30, 6, 0x1);
    test_exit();
    return 0;
}
