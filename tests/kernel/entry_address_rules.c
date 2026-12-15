// Which addresses are taken as the entry of a new thread, the function of a new callback and the
// handler of a new thread event handler. Each address is given to all three calls, the result of
// each is printed (0 when an object was made), and what was made is deleted at once. Nothing is
// started and no handler can run, since each is unregistered right away. The cases:
// - a function of this test, as the control, and the same address with the Thumb bit set, and two
//   bytes further in
// - a word of this test's data, with and without the Thumb bit
// - the last word of the last page of this test's code, the same address with the Thumb bit set
//   (which makes the word cross into the next page), an address 2 bytes before the end of that
//   page, and the first word of the next page
// - the address 0 and the address 1
// - the base of a 4 KiB USER_RW block and of a 4 KiB USER_MAIN_R block
// - the base of a 1 MiB block for code with the VM domain closed and open, and after it was freed
// - the base of a 4 KiB USER_RW block after it was freed
//
// On a PS Vita TV on firmware 3.65 the three calls agree on every address. They take this test's
// code with or without the Thumb bit and 2 bytes in, the last word of its last page, and the base
// of the block for code with the domain closed or open. They give 0x80020006 (ILLEGAL_ADDR) for
// this test's data, the last word of the code's last page with the Thumb bit, the address 2 bytes
// before the end of that page, the first word after it, the addresses 0 and 1, the USER_RW and
// USER_MAIN_R blocks, and each block once it was freed.
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000
#define PAGE 0x1000

// vitasdk has a stub for it but no prototype
int sceKernelFreeMemBlockForVM(SceUID uid);

static volatile int data_word = 1;

static int entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0;
}

// Gives addr to the three calls, prints the three results and deletes what was made
static void triple(const char *name, SceUIntPtr addr) {
    const SceUID thread = sceKernelCreateThread("entry rules", (SceKernelThreadEntry)addr,
        SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, 0, NULL);
    PRINTF(test_created(thread), "%s: a thread with it as its entry", name);
    if (thread >= 0)
        sceKernelDeleteThread(thread);
    const SceUID cb = sceKernelCreateCallback("entry rules", 0, (SceKernelCallbackFunction)addr, NULL);
    PRINTF(test_created(cb), "%s: a callback with it as its function", name);
    if (cb >= 0)
        sceKernelDeleteCallback(cb);
    const SceUID handler = sceKernelRegisterThreadEventHandler(
        "entry rules", 0, 8, (SceKernelThreadEventHandler)addr, NULL);
    PRINTF(test_created(handler), "%s: a thread event handler with it as its function", name);
    if (handler >= 0)
        sceKernelUnregisterThreadEventHandler(handler);
}

// Makes a block of the type and size, gives its base to the three calls, then frees it
static void block_case(const char *name, SceUInt32 type, SceSize size) {
    const SceUID block = sceKernelAllocMemBlock("entry rules block", type, size, NULL);
    PRINTF(test_created(block), "%s: allocate", name);
    void *base = NULL;
    if (block >= 0)
        sceKernelGetMemBlockBase(block, &base);
    triple(name, (SceUIntPtr)base);
    if (block >= 0)
        sceKernelFreeMemBlock(block);
}

// Makes a block for code, gives its base to the three calls with the VM domain closed, then open,
// then closed again after the block was freed
static void code_case(void) {
    const SceUID code = sceKernelAllocMemBlockForVM("entry rules code", MIB);
    PRINTF(test_created(code), "code block: allocate");
    void *base = NULL;
    if (code >= 0)
        sceKernelGetMemBlockBase(code, &base);
    triple("code block, domain closed", (SceUIntPtr)base);
    PRINTF(sceKernelOpenVMDomain(), "code block: open the domain");
    triple("code block, domain open", (SceUIntPtr)base);
    PRINTF(sceKernelCloseVMDomain(), "code block: close the domain");
    if (code >= 0)
        PRINTF(sceKernelFreeMemBlockForVM(code), "code block: free");
    triple("freed code block", (SceUIntPtr)base);
}

// Gives the base of a USER_RW block to the three calls after the block was freed
static void freed_case(void) {
    const SceUID block = sceKernelAllocMemBlock(
        "entry rules freed", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, NULL);
    PRINTF(test_created(block), "freed USER_RW block: allocate");
    void *base = NULL;
    if (block >= 0)
        sceKernelGetMemBlockBase(block, &base);
    if (block >= 0)
        PRINTF(sceKernelFreeMemBlock(block), "freed USER_RW block: free");
    triple("freed USER_RW block", (SceUIntPtr)base);
}

// Gives addresses at the end of the last page of this test's code to the three calls
static void code_end_cases(void) {
    SceKernelModuleInfo info = { .size = sizeof(info) };
    const SceUID module = sceKernelGetModuleIdByAddr((void *)entry);
    PRINTF(test_created(module), "own module");
    PRINTF(sceKernelGetModuleInfo(module, &info), "own module info");
    const SceUIntPtr end
        = ((SceUIntPtr)info.segments[0].vaddr + info.segments[0].memsz + PAGE - 1) & ~(SceUIntPtr)(PAGE - 1);
    triple("last word of the code's last page", end - 4);
    triple("last word of the code's last page with the Thumb bit", (end - 4) | 1);
    triple("2 bytes before the end of the code's last page", end - 2);
    triple("first word after the code's last page", end);
}

int main(void) {
    // The function's address has the Thumb bit, so it is cleared for the plain address
    const SceUIntPtr code = (SceUIntPtr)entry & ~(SceUIntPtr)1;
    triple("app code", code);
    triple("app code with the Thumb bit", code | 1);
    triple("app code 2 bytes in", code + 2);
    triple("app data", (SceUIntPtr)&data_word);
    triple("app data with the Thumb bit", (SceUIntPtr)&data_word | 1);
    code_end_cases();
    triple("address 0", 0);
    triple("address 1", 1);
    block_case("USER_RW", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB);
    block_case("USER_MAIN_R", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_R, 4 * KIB);
    code_case();
    freed_case();

    test_exit();
    return 0;
}
