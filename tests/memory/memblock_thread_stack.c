// The memory block behind a thread's stack. A thread with a 16 KiB stack is made and started, and
// ends at once. With the thread dormant, then after it is deleted, the test asks
// sceKernelGetMemBlockInfoByAddr about the stack base the thread info reports, the last byte of the
// stack, and the 4 bytes below the base, and sceKernelGetFreeMemorySize for the main free size,
// lined up on a MiB first so a page shows. The cases:
// - dormant: the info result at the base, whether the block starts at the base and maps exactly the
//   stack size, its type, the info result at the last byte, and the info result 4 bytes below the
//   base, where a guard page would be
// - deleted: the info result at the base
// - the KiB the main free size drops by when the thread is made, and whether the delete gives
//   them back
// Everything is measured first and printed at the end.
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000
#define STACK (16 * KIB)
#define MAX_PADS 300

static SceUID pads[MAX_PADS];
static int pad_count;

static int entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0;
}

static SceSize main_free(void) {
    SceKernelFreeMemorySizeInfo info = { .size = sizeof(info) };
    sceKernelGetFreeMemorySize(&info);
    return info.size_user;
}

// Makes 4 KiB blocks until the main free size drops, then frees the one it dropped at, so the next
// page taken shows as a MiB
static int line_up(void) {
    const SceSize start = main_free();
    while (pad_count < MAX_PADS) {
        const SceUID block = sceKernelAllocMemBlock("pad", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, NULL);
        if (block < 0)
            return block;
        if (main_free() < start)
            return sceKernelFreeMemBlock(block);
        pads[pad_count++] = block;
    }
    return -1;
}

// Returns whether thread is DORMANT, which it is once its exit has finished
static int thread_dormant(SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    return sceKernelGetThreadInfo(thread, &info) == 0 && info.status == SCE_THREAD_DORMANT;
}

static int info_at(SceUIntPtr addr, SceKernelMemBlockInfo *info) {
    info->size = sizeof(*info);
    return sceKernelGetMemBlockInfoByAddr((void *)addr, info);
}

int main(void) {
    const int lined_up = line_up();
    const SceSize before = main_free();
    const SceUID thread = sceKernelCreateThread("stack block", entry, 0x10000100, STACK, 0, 0, NULL);
    const SceSize created = main_free();
    int status = 0;
    const int started = thread >= 0 ? sceKernelStartThread(thread, 0, NULL) : thread;
    const int waited = thread >= 0 ? sceKernelWaitThreadEnd(thread, &status, NULL) : thread;
    // The end wait can return before the thread reads DORMANT, so the stack is looked at only once it does
    TEST_WAIT_FOR(thread_dormant(thread));

    SceKernelThreadInfo thread_info = { .size = sizeof(thread_info) };
    const int got_info = sceKernelGetThreadInfo(thread, &thread_info);
    const SceUIntPtr base = (SceUIntPtr)thread_info.stack;

    SceKernelMemBlockInfo at_base;
    const int base_result = info_at(base, &at_base);
    SceKernelMemBlockInfo at_end;
    const int end_result = info_at(base + STACK - 1, &at_end);
    SceKernelMemBlockInfo below;
    const int below_result = info_at(base - 4, &below);

    const int deleted = sceKernelDeleteThread(thread);
    SceKernelMemBlockInfo after;
    const int after_result = info_at(base, &after);
    const SceSize end = main_free();
    for (int i = 0; i < pad_count; i++)
        sceKernelFreeMemBlock(pads[i]);

    PRINT("line up the main free size", lined_up);
    PRINT("create the thread", test_created(thread));
    PRINT("start it", started);
    PRINT("wait for its end", waited);
    PRINT("get its info", got_info);
    PRINT("its stack size", thread_info.stackSize);
    PRINT("dormant: the info at the stack base", base_result);
    if (base_result == 0) {
        PRINT("dormant: the block starts at the stack base", (SceUIntPtr)at_base.mappedBase == base);
        PRINT("dormant: the block maps exactly the stack size", at_base.mappedSize == STACK);
        PRINT("dormant: the block's type", at_base.type);
    }
    PRINT("dormant: the info at the stack's last byte", end_result);
    PRINT("dormant: the info 4 bytes below the stack base", below_result);
    PRINT("delete it", deleted);
    PRINT("deleted: the info at the stack base", after_result);
    PRINT("KiB the main free size drops by when the thread is made", (before - created) / KIB);
    PRINT("the delete gives them back", end == before);
    test_exit();
    return 0;
}
