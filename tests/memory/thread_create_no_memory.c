// What sceKernelCreateThread gives when main memory runs out, and whether a create that fails gives
// back what it took. A thread takes its stack, a TLS block and a 4 KiB kernel stack from main memory.
// The test keeps a 1 MiB USER_RW block aside, then fills the rest of main memory with USER_RW blocks
// of 16 MiB, 1 MiB, 64 KiB and 4 KiB until each size is refused. Then it prints:
// - the error the last 4 KiB block got
// - the create of a thread with a 4 KiB stack with main memory used up
// - with the 1 MiB block freed, the create of a thread with a 2 MiB stack, which doesn't fit, and
//   whether the free memory is the same after it, to the page
// - the create of a thread with a 4 KiB stack in that 1 MiB, its delete, and whether the free memory
//   is the same after the delete, to the page
// The free memory is the biggest USER_RW block that fits, found page by page with one probe block
// live at a time. One create and delete before the first measure lets the kernel take the pages its
// own objects need for a thread, which it keeps. Everything is freed at the end.
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000
#define MAX_BLOCKS 96

static SceUID blocks[MAX_BLOCKS];
static int block_count;

static SceUID alloc_rw(const char *name, SceSize size) {
    return sceKernelAllocMemBlock(name, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, size, NULL);
}

// Makes blocks of size until one is refused, and returns the error of that one
static int fill(SceSize size) {
    while (block_count < MAX_BLOCKS) {
        const SceUID block = alloc_rw("fill", size);
        if (block < 0)
            return block;
        blocks[block_count++] = block;
    }
    return 0;
}

// The biggest USER_RW block that fits, to the page, with one probe block live at a time
static SceSize biggest_block(void) {
    SceSize low = 0, high = 2 * MIB;
    while (high - low > 4 * KIB) {
        const SceSize mid = (low + high) / 2 & ~(4 * KIB - 1);
        const SceUID block = alloc_rw("probe", mid);
        if (block < 0) {
            high = mid;
            continue;
        }
        sceKernelFreeMemBlock(block);
        low = mid;
    }
    return low;
}

static int entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0;
}

static SceUID create(SceSize stack_size) {
    return sceKernelCreateThread("no memory", entry, 0x10000100, stack_size, 0, 0, NULL);
}

int main(void) {
    const SceUID aside = alloc_rw("aside", MIB);
    fill(16 * MIB);
    fill(MIB);
    fill(64 * KIB);
    const int last_error = fill(4 * KIB);

    const SceUID used_up = create(4 * KIB);
    if (used_up >= 0)
        sceKernelDeleteThread(used_up);

    const int free_aside = sceKernelFreeMemBlock(aside);
    const SceUID warm_up = create(4 * KIB);
    if (warm_up >= 0)
        sceKernelDeleteThread(warm_up);
    const SceSize before = biggest_block();

    const SceUID too_big = create(2 * MIB);
    if (too_big >= 0)
        sceKernelDeleteThread(too_big);
    const SceSize after_failure = biggest_block();

    const SceUID fitting = create(4 * KIB);
    const int delete_fitting = fitting >= 0 ? sceKernelDeleteThread(fitting) : fitting;
    const SceSize after_delete = biggest_block();

    for (int i = 0; i < block_count; i++)
        sceKernelFreeMemBlock(blocks[i]);

    PRINT("make the 1 MiB block kept aside", test_created(aside));
    PRINT("the fill got some blocks", block_count > 0);
    PRINT("the fill stayed under its block limit", block_count < MAX_BLOCKS);
    PRINT("the last 4 KiB block of the fill", last_error);
    PRINT("main memory used up: create a thread with a 4 KiB stack", test_created(used_up));
    PRINT("free the 1 MiB block", free_aside);
    PRINT("1 MiB free: the warm up create", test_created(warm_up));
    PRINT("the biggest block that fits is over 960 KiB", before > 960 * KIB);
    PRINT("1 MiB free: create a thread with a 2 MiB stack", test_created(too_big));
    PRINT("after it, the free memory is the same", after_failure == before);
    PRINT("1 MiB free: create a thread with a 4 KiB stack", test_created(fitting));
    PRINT("delete it", delete_fitting);
    PRINT("after the delete, the free memory is the same", after_delete == before);

    test_exit();
    return 0;
}
