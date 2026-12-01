// The memory block lookups around the guard page below a thread's stack. For the main thread's stack
// and for the stack of a thread with a stack size of 0x4000 that never starts, with B the stack base
// and S the stack size from the thread's info, the test prints:
// - sceKernelGetMemBlockInfoByAddr for B - 0x1000, B - 1 and B, to see where the block's memory
//   starts
// - sceKernelFindMemBlockByAddr for B - 0x1000 with a size of 0, and for B - 0x1000 with a size of
//   S + 0x1000, the range that a block with the guard page would have
// - sceKernelGetMemBlockInfoByRange for B - 0x1000 with a size of 0x1000, for B - 0x1000 with a
//   size of 1 and for B with a size of S
// A find prints 0 when it gives a UID and the error when it fails. The second thread never starts
// and is deleted at the end, so its stack is only looked at.
//
// On a PS Vita TV on firmware 3.65 the page below the stack base is not mapped for the app. Every
// call that has B - 0x1000 or B - 1 as its address, the find with a size of 0 and with a size of
// S + 0x1000 and the info calls by address and by range over that page, gives 0x80022007
// whatever the size, as the address is probed before the block is looked up.
// The info by address for B works, and so does the info by range over the stack.
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"

#define PAGE 0x1000

static int entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0;
}

static int find_error(SceUIntPtr addr, SceSize size) {
    const SceUID uid = sceKernelFindMemBlockByAddr((const void *)addr, size);
    return uid < 0 ? uid : 0;
}

static int by_addr(SceUIntPtr addr) {
    SceKernelMemBlockInfo info = { .size = sizeof(info) };
    return sceKernelGetMemBlockInfoByAddr((void *)addr, &info);
}

static int by_range(SceUIntPtr addr, SceSize size) {
    SceKernelMemBlockInfo info = { .size = sizeof(info) };
    return sceKernelGetMemBlockInfoByRange((void *)addr, size, &info);
}

static void look(const char *name, SceUID thread) {
    SceKernelThreadInfo info = { .size = sizeof(info) };
    const int got = sceKernelGetThreadInfo(thread, &info);
    PRINTF(got, "%s: thread info", name);
    if (got < 0 || info.stack == NULL)
        return;
    const SceUIntPtr base = (SceUIntPtr)info.stack;
    const SceSize size = info.stackSize;
    PRINTF(base % PAGE == 0 && size % PAGE == 0, "%s: the stack base and size are page aligned",
        name);

    // The results are taken first, since each print takes a few milliseconds
    const int addr_guard = by_addr(base - PAGE);
    const int addr_below = by_addr(base - 1);
    const int addr_base = by_addr(base);
    const int find_guard = find_error(base - PAGE, 0);
    const int find_guard_whole = find_error(base - PAGE, size + PAGE);
    const int range_guard = by_range(base - PAGE, PAGE);
    const int range_guard_byte = by_range(base - PAGE, 1);
    const int range_stack = by_range(base, size);
    PRINTF(addr_guard, "%s: info by address of B - 0x1000", name);
    PRINTF(addr_below, "%s: info by address of B - 1", name);
    PRINTF(addr_base, "%s: info by address of B", name);
    PRINTF(find_guard, "%s: find B - 0x1000 with a size of 0", name);
    PRINTF(find_guard_whole, "%s: find B - 0x1000 with a size of S + 0x1000", name);
    PRINTF(range_guard, "%s: info by range of B - 0x1000 and 0x1000", name);
    PRINTF(range_guard_byte, "%s: info by range of B - 0x1000 and 1", name);
    PRINTF(range_stack, "%s: info by range of B and S", name);
}

int main(void) {
    look("main thread", 0);

    const SceUID thread = sceKernelCreateThread(
        "guard", entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, 0, NULL);
    PRINT("create the second thread", test_created(thread));
    if (thread >= 0) {
        look("dormant thread", thread);
        PRINT("delete the second thread", sceKernelDeleteThread(thread));
    }

    test_exit();
    return 0;
}
