// sceKernelWaitException with THREAD_ATTR_VM workers that fault. The cases:
// - the arguments, with no worker started: a type of 2, 0x400, 0x101 and 0, and an info size of 0x18
//   and 0x19. Each wait has a timeout of 20 ms.
// - the owner of the wait: thread A waits and the main thread waits too, then A's wait ends and the
//   main thread waits again
// - a worker loads from address 4 while nobody waits. The main thread waits for the worker to end
//   with a timeout, reads the worker's status, then waits for the exception and gets the record. The
//   info block is filled with 0xDEADBEEF first, to show which words the call writes.
// - a worker jumps to address 0, and the wait for type 0x100 gets the record
// - a worker runs BKPT, the wait for type 0x101 doesn't match it and times out, and the wait for 0x301
//   gets the record
//
// On a PS Vita TV on firmware 3.65 a type of 2 or 0x400 gives 0x8002000C, and an info size of 0x19
// gives 0x8002710B. A type of 0x101 or 0 is accepted and the wait times out with 0x80028005. While A
// waits the main thread's wait gives 0x80028321, and once A's wait ended it is accepted. The load
// from address 4 stops the worker with status 0x100. The wait for its end times out, and the
// exception is still queued and returned by a wait made later: 0 with the record of the worker,
// type 1 and address 4, and the two unknown words keep the filler. The jump to address 0 gives type
// 0x100, the worker's status 0x100 and the address word keeps the filler, since only a data abort
// stores an address. The BKPT worker has type 0x200, which a wait for 0x101 doesn't match.
#include "vm_fault.h"

// Loads from address 4, which no memory block maps
__attribute__((naked, target("arm"))) static int vm_worker_load(SceSize, void *) {
    __asm__ volatile("mov r0, #4\n\tldr r0, [r0]\n\tbx lr");
}

// Jumps to address 0, which no memory block maps
__attribute__((naked, target("arm"))) static int vm_worker_jump(SceSize, void *) {
    __asm__ volatile("mov r0, #0\n\tbx r0");
}

#define FILLER 0xDEADBEEF
// Short, so the cases that time out are quick. These waits end by their timeout and nothing else
// depends on how long they take.
#define SHORT_WAIT_US 20000

static SceUID a_done;
static volatile int a_result;

// Waits for an exception that never comes until its timeout
static int a_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    VmExceptionInfo info = { .size = sizeof(info) };
    SceUInt timeout = TEST_WAIT_US / 2;
    a_result = sceKernelWaitException(0x101, &info, &timeout);
    sceKernelSignalSema(a_done, 1);
    return 0;
}

static int wait_exception(int type, SceSize size, SceUInt timeout) {
    // A block bigger than the record, so a size of 0x19 is still memory the call can read
    struct {
        VmExceptionInfo info;
        SceUInt32 more[4];
    } block = { .info = { .size = size } };
    return sceKernelWaitException(type, &block.info, &timeout);
}

static void arguments(void) {
    PRINT("type 2", wait_exception(2, 0x18, SHORT_WAIT_US));
    PRINT("type 0x400", wait_exception(0x400, 0x18, SHORT_WAIT_US));
    PRINT("type 0x101", wait_exception(0x101, 0x18, SHORT_WAIT_US));
    PRINT("type 0", wait_exception(0, 0x18, SHORT_WAIT_US));
    PRINT("info size 0x19", wait_exception(0x101, 0x19, SHORT_WAIT_US));
    PRINT("info size 0x18", wait_exception(0x101, 0x18, SHORT_WAIT_US));
}

static void owner(void) {
    a_done = sceKernelCreateSema("a done", 0, 0, 1, NULL);
    const SceUID a = test_start_thread(a_entry);
    test_wait_until_waiting(a);
    PRINT("a waits, the main thread waits", wait_exception(0x101, 0x18, SHORT_WAIT_US));
    SceUInt timeout = 3 * TEST_WAIT_US;
    PRINT("wait for a's wait to end", sceKernelWaitSema(a_done, 1, &timeout));
    PRINT("a's wait", a_result);
    PRINT("the main thread waits after a", wait_exception(0x101, 0x18, SHORT_WAIT_US));
    test_join_thread(a);
    sceKernelDeleteSema(a_done);
}

static SceUID start_worker(SceKernelThreadEntry entry) {
    const SceUID worker = sceKernelCreateThread("worker", entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, THREAD_ATTR_VM, 0, NULL);
    PRINT("create the worker", test_created(worker));
    // A fault that the process doesn't survive cuts the output here
    PRINT("release the worker", 1);
    PRINT("start the worker", sceKernelStartThread(worker, 0, NULL));
    return worker;
}

static int worker_status(SceUID worker) {
    SceKernelThreadInfo thread = { .size = sizeof(thread) };
    TEST_WAIT_FOR(sceKernelGetThreadInfo(worker, &thread) == 0 && thread.status == 0x100);
    return thread.status;
}

static void print_record(SceUID worker, const VmExceptionInfo *info) {
    PRINT("the record is of the worker", info->thread == worker);
    PRINT("its type", info->type);
    PRINT("its first unknown word is the filler", info->unknown0 == FILLER);
    PRINT("its address", info->address);
    PRINT("its second unknown word is the filler", info->unknown1 == FILLER);
}

static void data_abort_no_waiter(void) {
    const SceUID worker = start_worker(vm_worker_load);
    PRINT("the worker's status", worker_status(worker));
    SceUInt timeout = SHORT_WAIT_US;
    PRINT("wait for the worker to end", sceKernelWaitThreadEnd(worker, NULL, &timeout));
    PRINT("the worker's status after that", worker_status(worker));
    VmExceptionInfo info = { FILLER, FILLER, FILLER, FILLER, FILLER, FILLER };
    info.size = 0x18;
    timeout = TEST_WAIT_US;
    PRINT("wait for the data abort", sceKernelWaitException(1, &info, &timeout));
    print_record(worker, &info);
}

static void prefetch_abort(void) {
    const SceUID worker = start_worker(vm_worker_jump);
    VmExceptionInfo info = { FILLER, FILLER, FILLER, FILLER, FILLER, FILLER };
    info.size = 0x18;
    SceUInt timeout = TEST_WAIT_US;
    PRINT("wait for the prefetch abort", sceKernelWaitException(0x100, &info, &timeout));
    print_record(worker, &info);
    PRINT("the worker's status", worker_status(worker));
}

static void bkpt_mask(void) {
    const SceUID worker = start_worker(vm_worker_bkpt);
    PRINT("the worker's status", worker_status(worker));
    VmExceptionInfo info = { FILLER, FILLER, FILLER, FILLER, FILLER, FILLER };
    info.size = 0x18;
    SceUInt timeout = SHORT_WAIT_US;
    PRINT("wait for type 0x101", sceKernelWaitException(0x101, &info, &timeout));
    timeout = TEST_WAIT_US;
    PRINT("wait for type 0x301", sceKernelWaitException(0x301, &info, &timeout));
    print_record(worker, &info);
}

int main(void) {
    arguments();
    owner();
    data_abort_no_waiter();
    prefetch_abort();
    bkpt_mask();
    test_exit();
    return 0;
}
