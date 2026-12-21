// How many bytes of the option struct sceKernelAllocMemBlock reads, for a struct that ends at the end
// of a mapped page with an unmapped page after it. The struct sits in a 4 KiB USER_RW block next to a
// page in no block, found as memblock_find_gaps does, and the test makes it fresh for each case:
// - a size 0x38 struct with attr 0
// - a size 0x3C struct with attr 0
// - a size 0x3C struct with HAS_ROUNDUP (0x2000) and word 14 set to 0x10000
// - a size 0x40 struct with only its first 0x3C bytes mapped, so its last word is past the page
// Each case is tried with a 4 KiB USER_RW block and with a 256 KiB USER_CDRAM_RW block. For each the
// test prints the result, and for the CDRAM block the KiB the CDRAM free size dropped by, measured
// as memblock_cdram_failed_validation does, or -1 when it can't be measured. Each case is printed
// once it is measured, before the next one runs, since an implementation that reads past the page
// may crash on a later case. The test ends with test_skip() if no block has a page in no block
// after it.
//
// On a PS Vita TV on firmware 3.65 the size 0x38 struct works. A size 0x3C struct at the page end
// gives 0x80022005 and takes no CDRAM, with and without HAS_ROUNDUP, so a size of 0x3C reads 0x40
// bytes. The size 0x40 struct with its last word unmapped gives 0x80022005 too.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define PAGE (4 * KIB)
#define UNIT (256 * KIB)
#define PROBES 320
#define CANDIDATES 16
#define CASES 4
#define ROUNDUP 0x2000

typedef struct Opt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUInt32 reserved;
    const char *baseBlockName;
    SceUInt32 extra[11];
} Opt;

typedef struct Case {
    const char *name;
    SceSize size;
    SceUInt32 attr;
    // The bytes of the struct that are mapped, counted back from the end of the page
    SceSize mapped;
    // The word 14 value, or 0 for none
    SceUInt32 roundup;
} Case;

static const Case cases[CASES] = {
    { "option size 0x38, attr 0", 0x38, 0, 0x38, 0 },
    { "option size 0x3C, attr 0", 0x3C, 0, 0x3C, 0 },
    { "option size 0x3C with HAS_ROUNDUP", 0x3C, ROUNDUP, 0x3C, 0x10000 },
    { "option size 0x40, 0x3C bytes mapped", 0x40, 0, 0x3C, 0 },
};

static SceUID probes[PROBES];
static SceUID gap_error;

static int reported(void) {
    SceKernelFreeMemorySizeInfo sizes = { .size = sizeof(sizes) };
    sceKernelGetFreeMemorySize(&sizes);
    return sizes.size_cdram;
}

static int measure(void) {
    const int start = reported();
    int made = 0, now = start;
    while (made < PROBES && now == start) {
        const SceUID block = sceKernelAllocMemBlock("free probe", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, UNIT, NULL);
        if (block < 0)
            break;
        probes[made++] = block;
        now = reported();
    }
    for (int i = 0; i < made; i++)
        sceKernelFreeMemBlock(probes[i]);
    return now == start ? -1 : start + (made - 1) * UNIT;
}

// Makes a 4 KiB USER_RW block and sets its base, or sets uid to the error and makes nothing
static void make_page(SceUID *uid, char **base) {
    void *addr = NULL;
    *uid = sceKernelAllocMemBlock("page", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, PAGE, NULL);
    if (*uid < 0)
        return;
    if (sceKernelGetMemBlockBase(*uid, &addr) < 0 || addr == NULL) {
        sceKernelFreeMemBlock(*uid);
        *uid = -1;
        return;
    }
    *base = addr;
}

int main(void) {
    static SceUID blocks[CANDIDATES], spacers[CANDIDATES];
    static char *bases[CANDIDATES], *spacer_bases[CANDIDATES];
    int made = 1;
    for (int i = 0; i < CANDIDATES; i++) {
        make_page(&blocks[i], &bases[i]);
        make_page(&spacers[i], &spacer_bases[i]);
        made &= blocks[i] >= 0 && spacers[i] >= 0;
    }
    // Nothing is made from here on, so the spacers' pages stay in no block
    for (int i = 0; i < CANDIDATES; i++)
        if (spacers[i] >= 0)
            sceKernelFreeMemBlock(spacers[i]);
    if (!made) {
        PRINT("make the candidate blocks", 1);
        for (int i = 0; i < CANDIDATES; i++)
            if (blocks[i] >= 0)
                sceKernelFreeMemBlock(blocks[i]);
        test_exit();
        return 0;
    }
    gap_error = sceKernelFindMemBlockByAddr(spacer_bases[0], 0);
    if (gap_error >= 0) {
        PRINT("find the base of a freed spacer", gap_error);
        for (int i = 0; i < CANDIDATES; i++)
            sceKernelFreeMemBlock(blocks[i]);
        test_exit();
        return 0;
    }

    int gap = -1;
    for (int i = 0; i < CANDIDATES && gap < 0; i++)
        if (sceKernelFindMemBlockByAddr(bases[i] + PAGE, 0) == gap_error)
            gap = i;
    if (gap < 0) {
        for (int i = 0; i < CANDIDATES; i++)
            sceKernelFreeMemBlock(blocks[i]);
        test_skip("no 4 KiB block has a page in no block after it");
        return 0;
    }
    // Printed once the test knows it runs, since a skip prints nothing but its own line
    PRINT("find the base of a freed spacer", gap_error);

    char *page_end = bases[gap] + PAGE;
    measure();
    for (int i = 0; i < CASES; i++) {
        Opt opt;
        sceClibMemset(&opt, 0, sizeof(opt));
        opt.size = cases[i].size;
        opt.attr = cases[i].attr;
        opt.extra[9] = cases[i].roundup;
        char *at = page_end - cases[i].mapped;
        sceClibMemcpy(at, &opt, cases[i].mapped);

        const SceUID page = sceKernelAllocMemBlock("page opt", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, PAGE, (SceKernelAllocMemBlockOpt *)at);
        const int page_result = test_created(page);
        if (page >= 0)
            sceKernelFreeMemBlock(page);

        const int before = measure();
        const SceUID cdram = sceKernelAllocMemBlock("cdram opt", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, UNIT, (SceKernelAllocMemBlockOpt *)at);
        const int cdram_result = test_created(cdram);
        const int after = measure();
        const int dropped = before < 0 || after < 0 ? -1 : (before - after) / KIB;
        if (cdram >= 0)
            sceKernelFreeMemBlock(cdram);

        // Printed before the next case, which may crash an implementation that reads past the page
        PRINTF(page_result, "%s: 4 KiB USER_RW allocate", cases[i].name);
        PRINTF(cdram_result, "%s: 256 KiB USER_CDRAM_RW allocate", cases[i].name);
        PRINTF(dropped, "%s: the KiB the CDRAM free size dropped by", cases[i].name);
    }

    for (int i = 0; i < CANDIDATES; i++)
        sceKernelFreeMemBlock(blocks[i]);
    test_exit();
    return 0;
}
