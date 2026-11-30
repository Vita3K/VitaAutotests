// sceKernelFindMemBlockByAddr and sceKernelGetMemBlockInfoByRange for the blocks that have no UID
// the process can find, the main thread's stack and the block that holds the test's code, with
// every form of address and size. For each of the two blocks the test takes the base and the size
// the info call by address reports, then prints:
// - the find with size 0 at the base, in the middle and at the last byte
// - the find with the block's whole size at the base (the exact node), a page less, size 1, and
//   the whole size less a page from the next page (the two with a page less only when the block is
//   larger than a page)
// - the find with size 1 at the last byte and with size 2 at the byte before it
// - the info by range for the base with a size of 1 and with the whole size, and for the last page
//   with one page
// - the info by range from the stack's last page with one page, two pages and the stack's whole
//   size. What is above the stack depends on the layout, so for the two longer ranges the test
//   prints only that they are refused, with 0x80022007 for a page in no block or 0x80024B09 for a
//   page in another block.
// The thread's stack size from its info is compared with the size the block reports.
//
// On a PS Vita TV on firmware 3.65 the find goes by the node the way it does for any block, and the
// answer then depends on whether the process has a UID for the node. Neither block has one, so the
// find gives 0x80024501 (INVALID_UID) for size 0 at any address of the block, and 0x80020001 (ERROR)
// for every size that isn't 0, also the whole size the block reports at its base, since no node
// matches it, so the missing UID is never looked at. The info by range reports the
// block for every range inside it. A range that runs on to a page in no block gives 0x80022007
// (VA2PA_FAULT), and one that runs into another block gives 0x80024B09 (INVALID_PARAMETER_RANGE).
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"

#define KIB 0x400
#define PAGE (4 * KIB)

static int info_range(void *addr, SceSize size) {
    SceKernelMemBlockInfo info = { .size = sizeof(info) };
    return sceKernelGetMemBlockInfoByRange(addr, size, &info);
}

static __attribute__((noinline)) int code_function(int value) {
    return value + 1;
}

static void look(const char *name, void *address, SceSize reported_size) {
    SceKernelMemBlockInfo block = { .size = sizeof(block) };
    const int info = sceKernelGetMemBlockInfoByAddr(address, &block);
    PRINTF(info, "%s: info by address", name);
    if (info != 0)
        return;
    char *const base = block.mappedBase;
    const SceSize size = block.mappedSize;
    PRINTF(size % PAGE == 0, "%s: the size is a multiple of a page", name);
    PRINTF(size > PAGE, "%s: the block is larger than a page", name);
    if (reported_size != 0)
        PRINTF(size == reported_size, "%s: the size is the size the thread reports", name);

    PRINTF(sceKernelFindMemBlockByAddr(base, 0), "%s: find the base, size 0", name);
    PRINTF(sceKernelFindMemBlockByAddr(base + size / 2, 0), "%s: find the middle, size 0", name);
    PRINTF(sceKernelFindMemBlockByAddr(base + size - 1, 0), "%s: find the last byte, size 0", name);
    PRINTF(sceKernelFindMemBlockByAddr(base, size), "%s: find the base, the whole size", name);
    if (size > PAGE)
        PRINTF(sceKernelFindMemBlockByAddr(base, size - PAGE), "%s: find the base, a page less", name);
    PRINTF(sceKernelFindMemBlockByAddr(base, 1), "%s: find the base, size 1", name);
    if (size > PAGE)
        PRINTF(sceKernelFindMemBlockByAddr(base + PAGE, size - PAGE),
            "%s: find the next page, the whole size less a page", name);
    PRINTF(sceKernelFindMemBlockByAddr(base + size - 1, 1), "%s: find the last byte, size 1", name);
    PRINTF(sceKernelFindMemBlockByAddr(base + size - 2, 2),
        "%s: find the last two bytes, size 2", name);

    PRINTF(info_range(base, 1), "%s: info by range, the base, size 1", name);
    PRINTF(info_range(base, size), "%s: info by range, the base, the whole size", name);
    PRINTF(info_range(base + size - PAGE, PAGE), "%s: info by range, the last page", name);
}

int main(void) {
    SceKernelThreadInfo thread = { .size = sizeof(thread) };
    sceKernelGetThreadInfo(0, &thread);
    look("the main thread's stack", thread.stack, thread.stackSize);
    look("the code", (void *)code_function, 0);

    // The range from the last page of the stack up, which prints what is above the stack
    char *const stack = thread.stack;
    SceKernelMemBlockInfo block = { .size = sizeof(block) };
    if (sceKernelGetMemBlockInfoByAddr(stack, &block) == 0) {
        char *const last_page = (char *)block.mappedBase + block.mappedSize - PAGE;
        PRINTF(info_range(last_page, PAGE), "the stack's last page, one page");
        // What is above the stack depends on the layout, so these print only that the range is refused
        const int two = info_range(last_page, 2 * PAGE);
        const int whole = info_range(last_page, block.mappedSize);
        PRINTF(two == (int)0x80022007 || two == (int)0x80024B09, "the stack's last page, two pages, is refused");
        PRINTF(whole == (int)0x80022007 || whole == (int)0x80024B09, "the stack's last page, the whole stack, is refused");
    }
    test_exit();
    return 0;
}
