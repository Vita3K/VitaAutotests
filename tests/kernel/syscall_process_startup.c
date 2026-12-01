// The calls libkernel makes once per process: registering its addresses with the kernel, getting
// the timer registers, and the backtrace calls. The registration is given sizes 0x18 and 0x20,
// NULL, unmapped and cut short blocks, and then a second valid one with other addresses and a word
// as the process time base, which the call doesn't write when the first registration won. A thread
// entry and a callback print whether their return address is inside SceLibKernel, and a thread
// prints whether the lowest word of its stack holds its thread id, before and after it starts.
// Unmapped means the first page of the address space, and a block cut short has its first bytes in
// a memory block and the rest after the block end, where no block is. The cases:
// - the registration with size 0x18 and with size 0x20
// - the second registration with other addresses, and the time base word after it
// - the return address a thread entry and a callback see
// - the lowest stack word of a thread before and after it starts
// - the timer registers twice: the same address, and offsets 8 to 0x1C read
// - sceKernelBacktrace and sceKernelBacktraceSelf with room for 8 bytes of frames
// - sceKernelBacktrace with NULL frames and size 0, with size 4 and with mode 4
// - last, the registration and the backtrace syscall with NULL, unmapped and cut short blocks, and
//   the timer registers with NULL and unmapped out pointers
//
// On a PS Vita TV on firmware 3.65 the registrations with size 0x18, 0x20 and 0 give 0x80020005.
// The second valid one gives 0 and writes neither the time base word nor the pm user enable word,
// also when it is repeated. A thread entry and a callback both return into SceLibKernel. The lowest
// stack word is not the thread id, neither before nor after the start. The timer registers give 0
// and the same address twice, not NULL, and offsets 8 to 0x1C can be read. sceKernelBacktrace with
// thread 0, with NULL frames and size 0, with size 4 and with mode 4, and sceKernelBacktraceSelf,
// all give 0x80020008 and don't write the count. The backtrace syscall gives 0x80020008 with a
// block, with a block 0x10 from the end and with an unmapped count pointer. With no block, an
// unmapped block and a block cut short it gives 0x80022005. The registration gives 0x80022005 for
// the same three blocks and 0 for a block at the end. The timer registers give 0x80022005 for a
// NULL and for an unmapped pointer.
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/sysmem.h>

#include "block_past_end.h"
#include "syscalls.h"
#include "test.h"

#define UNMAPPED ((void *)0x10)
#define MARKER 0x1122334455667788ull

static SceUID thread_id;
static volatile int thread_lr_module = -1;
static volatile int callback_lr_module = -1;
static volatile SceUInt32 stack_word_after = 0;
static volatile SceUInt32 stack_word_before = 0;

// The module id of SceLibKernel, or a negative error
static SceUID find_libkernel(void) {
    SceUID modules[64];
    SceSize count = 64;
    if (sceKernelGetModuleList(0xFF, modules, &count) < 0)
        return -1;
    for (SceSize i = 0; i < count; i++) {
        SceKernelModuleInfo info;
        info.size = sizeof(info);
        if (sceKernelGetModuleInfo(modules[i], &info) == 0 && sceClibStrcmp(info.module_name, "SceLibKernel") == 0)
            return modules[i];
    }
    return -2;
}

static int entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceKernelThreadInfo info = { .size = sizeof(info) };
    sceKernelGetThreadInfo(thread_id, &info);
    stack_word_after = *(volatile SceUInt32 *)info.stack;
    thread_lr_module = sceKernelGetModuleIdByAddr(__builtin_return_address(0));
    return 0;
}

static int callback(int notify_id, int count, int arg, void *common) {
    (void)notify_id;
    (void)count;
    (void)arg;
    (void)common;
    callback_lr_module = sceKernelGetModuleIdByAddr(__builtin_return_address(0));
    return 0;
}

int main(void) {
    // Registration
    SceUInt64 time_base = MARKER;
    SceUInt32 pm_enable = 0x5A5A5A5A;
    union {
        LibkernelAddressesBlock block;
        SceUInt32 words[8];
    } registration;
    sceClibMemset(&registration, 0, sizeof(registration));
    registration.block.size = 0x18;
    PRINT("register with size 0x18", syscall_register_libkernel_addresses(&registration.block));
    registration.block.size = 0x20;
    PRINT("register with size 0x20", syscall_register_libkernel_addresses(&registration.block));
    registration.block.size = 0;
    PRINT("register with size 0", syscall_register_libkernel_addresses(&registration.block));

    registration.block.size = sizeof(LibkernelAddressesBlock);
    registration.block.addresses[0] = (void *)0x81000000;
    registration.block.addresses[1] = (void *)0x81000004;
    registration.block.addresses[2] = (void *)0x81000008;
    registration.block.addresses[3] = (void *)0x8100000C;
    registration.block.addresses[4] = &time_base;
    registration.block.addresses[5] = &pm_enable;
    PRINT("register again with other addresses", syscall_register_libkernel_addresses(&registration.block));
    PRINT("the time base word is unwritten", time_base == MARKER);
    PRINT("the pm user enable word is unwritten", pm_enable == 0x5A5A5A5A);
    PRINT("register again", syscall_register_libkernel_addresses(&registration.block));
    PRINT("the time base word is still unwritten", time_base == MARKER);

    // The return addresses
    const SceUID libkernel = find_libkernel();
    PRINT("find SceLibKernel", test_created(libkernel));
    thread_id = sceKernelCreateThread("test", entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, 0, NULL);
    PRINT("create the thread", test_created(thread_id));
    SceKernelThreadInfo info = { .size = sizeof(info) };
    PRINT("get the thread info", sceKernelGetThreadInfo(thread_id, &info));
    stack_word_before = *(volatile SceUInt32 *)info.stack;
    PRINT("lowest stack word is the thread id before the start", stack_word_before == (SceUInt32)thread_id);
    PRINT("start the thread", sceKernelStartThread(thread_id, 0, NULL));
    sceKernelWaitThreadEnd(thread_id, NULL, NULL);
    PRINT("lowest stack word is the thread id after the start", stack_word_after == (SceUInt32)thread_id);
    PRINT("a thread entry returns into a module", thread_lr_module >= 0);
    PRINT("a thread entry returns into SceLibKernel", thread_lr_module == libkernel);
    sceKernelDeleteThread(thread_id);

    const SceUID callback_id = sceKernelCreateCallback("callback", 0, callback, NULL);
    PRINT("create the callback", test_created(callback_id));
    PRINT("notify the callback", sceKernelNotifyCallback(callback_id, 0));
    PRINT("run the callbacks", sceKernelCheckCallback());
    PRINT("a callback returns into a module", callback_lr_module >= 0);
    PRINT("a callback returns into SceLibKernel", callback_lr_module == libkernel);
    sceKernelDeleteCallback(callback_id);

    // Backtraces
    SceUInt32 frames[64];
    SceUInt32 frame_count = 0xDEAD;
    PRINT("backtrace of thread 0", sceKernelBacktrace(0, frames, 8, &frame_count, 0));
    PRINT("backtrace of thread 0 wrote the count", frame_count != 0xDEAD);
    frame_count = 0xDEAD;
    PRINT("backtrace of the calling thread", sceKernelBacktraceSelf(frames, 8, &frame_count, 0));
    PRINT("backtrace of the calling thread wrote the count", frame_count != 0xDEAD);
    frame_count = 0xDEAD;
    PRINT("backtrace with NULL frames and size 0", sceKernelBacktrace(0, NULL, 0, &frame_count, 0));
    PRINT("that wrote the count", frame_count != 0xDEAD);
    frame_count = 0xDEAD;
    PRINT("backtrace with size 4", sceKernelBacktrace(0, frames, 4, &frame_count, 0));
    PRINT("that wrote the count", frame_count != 0xDEAD);
    frame_count = 0xDEAD;
    PRINT("backtrace with mode 4", sceKernelBacktrace(0, frames, 8, &frame_count, 4));
    PRINT("that wrote the count", frame_count != 0xDEAD);

    // Timer registers
    void *registers_a = NULL;
    void *registers_b = NULL;
    PRINT("get the timer registers", syscall_get_timer5_reg(&registers_a));
    PRINT("get the timer registers again", syscall_get_timer5_reg(&registers_b));
    PRINT("the same address both times", registers_a == registers_b);
    PRINT("the address is not NULL", registers_a != NULL);

    // Cases that may fault an implementation go last, after every object is made
    const int found = past_end_open();
    if (found <= 0) {
        if (found == 0)
            test_skip_late("no block has 64 KiB in no block after it");
        else
            test_exit();
        return 0;
    }
    char *const end = past_end_end();
    BacktraceBlock backtrace_block = { &frame_count, 0, { 0, 0 } };
    PRINT("backtrace syscall with a block", syscall_backtrace(0, frames, 8, &backtrace_block));
    PRINT("backtrace syscall with no block", syscall_backtrace(0, frames, 8, NULL));
    PRINT("backtrace syscall with an unmapped block", syscall_backtrace(0, frames, 8, UNMAPPED));
    PRINT("backtrace syscall with a block cut short", syscall_backtrace(0, frames, 8, (const BacktraceBlock *)(end - 8)));
    PRINT("backtrace syscall with a block 0x10 from the end", syscall_backtrace(0, frames, 8, (const BacktraceBlock *)(end - 0x10)));
    const BacktraceBlock bad_count = { UNMAPPED, 0, { 0, 0 } };
    PRINT("backtrace syscall with an unmapped count", syscall_backtrace(0, frames, 8, &bad_count));

    PRINT("register with no block", syscall_register_libkernel_addresses(NULL));
    PRINT("register with an unmapped block", syscall_register_libkernel_addresses(UNMAPPED));
    PRINT("register with a block cut short", syscall_register_libkernel_addresses((const LibkernelAddressesBlock *)(end - 0x10)));
    LibkernelAddressesBlock *const at_end = (LibkernelAddressesBlock *)(end - sizeof(LibkernelAddressesBlock));
    *at_end = registration.block;
    PRINT("register with a block at the end", syscall_register_libkernel_addresses(at_end));

    PRINT("get the timer registers with no pointer", syscall_get_timer5_reg(NULL));
    PRINT("get the timer registers with an unmapped pointer", syscall_get_timer5_reg(UNMAPPED));

    // The registers are read last
    volatile SceUInt32 *const regs = registers_a;
    SceUInt32 sum = 0;
    for (int offset = 8; regs && offset <= 0x1C; offset += 4)
        sum += regs[offset / 4];
    PRINT("read offsets 8 to 0x1C of the timer registers", 0);
    (void)sum;

    past_end_close();
    test_exit();
    return 0;
}
