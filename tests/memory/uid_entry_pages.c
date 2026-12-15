// When the pages that hold a process's UID entries are charged to the main free size. The test
// makes four 4 KiB USER_RW blocks that can be opened, and lines the main free size up at a whole
// MiB by making 4 KiB blocks until the reported size drops, as memblock_free_steps does. Then it
// opens the blocks 1, 64, 127, 128, 129, 192 and 256 times in all, each count on top of the
// opens before it. An open takes a UID of its own and no memory besides, so only the pages that
// hold UIDs can take any: the KiB taken from the main free size after each count. Then it closes
// every open and prints the KiB that came back. Then it opens 256 again and prints the KiB taken
// by that. Everything is measured first and printed after, so the output file the test writes
// doesn't take memory in between.
//
// On a PS Vita TV on firmware 3.65 the main free size drops by 1 MiB within the first 64 opens and
// drops no further up to 256 opens. Closing them all gives nothing back, and 256 opens made again
// take nothing more.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define ENABLE_OPEN 0x4000
#define BLOCKS 4
#define MAX_PADS 260
#define MAX_OPENS 256
#define STEPS 7

// The option struct games pass, which ends at strBaseBlockName
typedef struct AllocOpt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUInt32 reserved;
    const char *baseBlockName;
} AllocOpt;

static SceUID originals[BLOCKS];
static SceUID pads[MAX_PADS];
static SceUID opened[MAX_OPENS];
static int pad_count;
static const char *const names[BLOCKS] = { "uid pages 0", "uid pages 1", "uid pages 2", "uid pages 3" };
static const int counts[STEPS] = { 1, 64, 127, 128, 129, 192, 256 };

static int free_main(void) {
    SceKernelFreeMemorySizeInfo info = { .size = sizeof(info) };
    sceKernelGetFreeMemorySize(&info);
    return info.size_user;
}

// Makes 4 KiB blocks until the reported main free size drops, then frees the one it dropped at
static int line_up(void) {
    const int start = free_main();
    while (pad_count < MAX_PADS) {
        const SceUID block = sceKernelAllocMemBlock("pad", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, NULL);
        if (block < 0)
            return block;
        if (free_main() < start)
            return sceKernelFreeMemBlock(block);
        pads[pad_count++] = block;
    }
    return -1;
}

// Opens blocks until count are open, returns how many opens failed
static int open_to(int *open_count, int count) {
    int failed = 0;
    while (*open_count < count) {
        const SceUID uid = sceKernelOpenMemBlock(names[*open_count % BLOCKS], 0x10);
        if (uid < 0) {
            failed++;
            count--;
            continue;
        }
        opened[(*open_count)++] = uid;
    }
    return failed;
}

static int close_all(int *open_count) {
    int failed = 0;
    while (*open_count > 0)
        failed += sceKernelCloseMemBlock(opened[--*open_count]) < 0;
    return failed;
}

int main(void) {
    int made = 0;
    for (int i = 0; i < BLOCKS; i++) {
        AllocOpt opt = { .size = sizeof(opt), .attr = ENABLE_OPEN };
        originals[i] = sceKernelAllocMemBlock(
            names[i], SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, (SceKernelAllocMemBlockOpt *)&opt);
        made += originals[i] >= 0;
    }
    if (made != BLOCKS) {
        PRINT("make the four blocks", made);
        for (int i = 0; i < BLOCKS; i++)
            if (originals[i] >= 0)
                sceKernelFreeMemBlock(originals[i]);
        test_exit();
        return 0;
    }
    const int lined_up = line_up();

    int open_count = 0, open_failed = 0;
    int taken[STEPS];
    const int start = free_main();
    for (int i = 0; i < STEPS; i++) {
        open_failed += open_to(&open_count, counts[i]);
        taken[i] = start - free_main();
    }
    const int full = free_main();
    const int close_failed = close_all(&open_count);
    const int after_close = free_main();
    const int reopen_failed = open_to(&open_count, MAX_OPENS);
    const int after_reopen = free_main();
    close_all(&open_count);

    int freed = 0;
    for (int i = 0; i < pad_count; i++)
        freed += sceKernelFreeMemBlock(pads[i]) == 0;
    for (int i = 0; i < BLOCKS; i++)
        freed += sceKernelFreeMemBlock(originals[i]) == 0;

    PRINT("line up the main free size", lined_up);
    PRINT("the opens that fail", open_failed);
    for (int i = 0; i < STEPS; i++)
        PRINTF(taken[i] / KIB, "after %d opens: KiB taken from main", counts[i]);
    PRINT("the closes that fail", close_failed);
    PRINT("KiB that came back after closing them all", (after_close - full) / KIB);
    PRINT("the opens that fail the second time", reopen_failed);
    PRINT("KiB taken by 256 opens made again", (after_close - after_reopen) / KIB);
    PRINT("every free works", freed == pad_count + BLOCKS);
    test_exit();
    return 0;
}
