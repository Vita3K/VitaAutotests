// Where a thread's stack block is placed. For each stack size S below, the test makes four dormant
// threads, each after a 4 KiB USER_RW block so the free memory doesn't start at the same place, and
// counts the threads whose stack base B is:
// - a multiple of the biggest power of two in S + 0x1000, up to 1 MiB, once 0x1000 is taken off B,
//   as for a block of S and a page below it placed by its size
// - a multiple of the biggest power of two in S, up to 1 MiB, as for a block of S placed by its size
// The sizes are 0x2000, 0x3000, 0x7000, 0xF000, 0x1F000, 0xFF000 and 0x200000, so the two powers of
// two differ for most of them. Four USER_RW blocks of 0x7000 the app makes the same way are
// counted against 0x4000 first. Everything is freed before the next size.
//
// On a PS Vita TV on firmware 3.65 every stack base is a page above a multiple of the biggest power
// of two in S + 0x1000, up to 1 MiB, and none is a multiple of the one in S. A stack is placed like
// a block of S + 0x1000 bytes by its size, with the stack above its first page. The blocks of
// 0x7000 are all on a multiple of 0x4000.
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <stdint.h>

#include "test.h"

#define PAGE 0x1000
#define MIB 0x100000
#define COUNT 4

static int entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0;
}

// The biggest power of two in size, up to 1 MiB
static SceSize size_alignment(SceSize size) {
    SceSize alignment = PAGE;
    while (alignment * 2 <= size && alignment < MIB)
        alignment *= 2;
    return alignment;
}

static void app_blocks(void) {
    SceUID blocks[COUNT], spacers[COUNT];
    int aligned = 0, made = 0;
    for (int i = 0; i < COUNT; i++) {
        spacers[i] = sceKernelAllocMemBlock("spacer", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, PAGE, NULL);
        blocks[i] = sceKernelAllocMemBlock("block", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x7000, NULL);
        void *base = NULL;
        if (blocks[i] >= 0 && sceKernelGetMemBlockBase(blocks[i], &base) == 0) {
            made++;
            aligned += (uintptr_t)base % 0x4000 == 0;
        }
    }
    for (int i = 0; i < COUNT; i++) {
        if (blocks[i] >= 0)
            sceKernelFreeMemBlock(blocks[i]);
        if (spacers[i] >= 0)
            sceKernelFreeMemBlock(spacers[i]);
    }
    PRINT("blocks of 0x7000: made", made);
    PRINT("blocks of 0x7000: bases that are multiples of 0x4000", aligned);
}

static void stacks(SceSize size) {
    SceUID threads[COUNT], spacers[COUNT];
    int made = 0, with_page = 0, without_page = 0;
    for (int i = 0; i < COUNT; i++) {
        spacers[i] = sceKernelAllocMemBlock("spacer", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, PAGE, NULL);
        threads[i] = sceKernelCreateThread("aligned stack", entry, 0x10000100, size, 0, 0, NULL);
        SceKernelThreadInfo info = { .size = sizeof(info) };
        if (threads[i] < 0 || sceKernelGetThreadInfo(threads[i], &info) != 0)
            continue;
        const uintptr_t base = (uintptr_t)info.stack;
        made++;
        with_page += (base - PAGE) % size_alignment(size + PAGE) == 0;
        without_page += base % size_alignment(size) == 0;
    }
    for (int i = 0; i < COUNT; i++) {
        if (threads[i] >= 0)
            sceKernelDeleteThread(threads[i]);
        if (spacers[i] >= 0)
            sceKernelFreeMemBlock(spacers[i]);
    }
    PRINTF(made, "a stack of 0x%X: threads made", size);
    PRINTF(with_page, "a stack of 0x%X: bases a page above a multiple of 0x%X", size, size_alignment(size + PAGE));
    PRINTF(without_page, "a stack of 0x%X: bases that are multiples of 0x%X", size, size_alignment(size));
}

int main(void) {
    app_blocks();
    static const SceSize sizes[] = { 0x2000, 0x3000, 0x7000, 0xF000, 0x1F000, 0xFF000, 0x200000 };
    for (unsigned i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++)
        stacks(sizes[i]);
    test_exit();
    return 0;
}
