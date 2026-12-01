// The order of the checks of the condition, lightweight condition and thread create calls and of
// the thread start call, called directly with the argument blocks libkernel builds for them. Unmapped
// means the first page of the address space. A thread is made dormant and started with a bad
// argument pointer, then started again to see it was left dormant. The cases:
// - the condition create with a bad attr and an unknown mutex, with a bad attr, with an option size
//   above the struct, each next to a live mutex, and with an unmapped option next to both
// - the lightweight condition create with a NULL name and a NULL mutex, with an unmapped mutex or
//   name, with a NULL work area, with a bad attr and an unmapped mutex and with a NULL option
// - the thread create with a bad affinity and a data entry, through the call and the syscall, with a
//   bad option size, and with an unreadable name or block next to them
// - the thread start with an argument size above the stack and one that fits, each with an unmapped
//   or NULL argument pointer, and with thread 0 and an unknown thread
//
// On a PS Vita TV on firmware 3.65 the condition create gives 0x80028141 for an unknown mutex, also
// with a bad attr or an option size above the struct, and 0x8002000E for a bad attr, also with an
// option size above the struct. The option size above the struct gives 0x8002000B. An unmapped
// option gives 0x80022005, also with a bad attr and an unknown mutex. A NULL name gives 0x80020006
// and an unmapped name 0x80022005, each before the unknown mutex. The lightweight condition create
// gives 0 with no option and with an option of size 4, 0x8002000B for the size above the struct and
// 0x8002000E for a bad attr. A NULL name, a NULL mutex and a NULL work area give 0x80020006, also
// together. An unmapped name, mutex, option or block and a NULL block give 0x80022005, also with a
// NULL name, a NULL mutex or a bad attr. The thread create gives 0x80028025 for a bad affinity and
// 0x80020006 for a data entry, and 0x80028025 for both, the same through the call and the syscall.
// A bad option size gives 0x8002000B, also with a bad affinity, and an unmapped option 0x80022005,
// also with a bad affinity. An unreadable or NULL name, a NULL block and an unmapped block give
// 0x80022005, also with a bad option size. The thread start gives 0x80020005 for a size above the
// stack, also with an unmapped argument pointer, and 0x80022005 for an unmapped pointer with a size
// that fits. Thread 0 gives 0x80028022 and an unknown thread 0x80028021 before the pointer is read.
// A NULL pointer with a size gives 0, so the failed starts left the thread dormant.
#include <psp2/kernel/threadmgr.h>

#include "syscalls.h"
#include "test.h"

#define NO_OBJECT 0x12345
#define BAD_ATTR 0x1
#define BAD_AFFINITY 0x10000000
#define COND_OPTION_WORDS 2
#define THREAD_OPTION_WORDS 0x40

static const void *const unmapped = (const void *)0x10;
static SceKernelLwMutexWork lw_mutex;
static SceKernelLwCondWork lw_cond;
static char data_entry[0x100];

static int thread_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0;
}

// Prints the result of a condition create and deletes the condition if it was made
static void cond_result(const char *label, SceUID cond) {
    PRINTF(test_created(cond), "%s", label);
    if (cond >= 0)
        sceKernelDeleteCond(cond);
}

// Prints the result of a lightweight condition create and deletes the condition if it was made
static void lw_cond_result(const char *label, SceInt32 result) {
    PRINTF(result, "%s", label);
    if (result == 0)
        sceKernelDeleteLwCond(&lw_cond);
}

// Prints the result of a thread create and deletes the thread if it was made
static void thread_result(const char *label, SceUID thread) {
    PRINTF(test_created(thread), "%s", label);
    if (thread >= 0)
        sceKernelDeleteThread(thread);
}

int main(void) {
    const SceUID mutex = sceKernelCreateMutex("mutex", 0, 0, NULL);
    PRINT("create the mutex", test_created(mutex));
    sceKernelCreateLwMutex(&lw_mutex, "lw mutex", 0, 0, NULL);
    SceSize cond_big_option[COND_OPTION_WORDS] = { sizeof(cond_big_option), 0 };
    SceSize cond_ok_option[COND_OPTION_WORDS] = { 4, 0 };
    SceSize thread_big_option[THREAD_OPTION_WORDS] = { sizeof(thread_big_option) };
    const CreateThreadBlock plain = { sizeof(plain), 0x4000, 0, 0, NULL, (const void *)main };

    // Conditions
    cond_result("create", syscall_create_cond("cond", 0, mutex, NULL));
    cond_result("create with an option of size 4", syscall_create_cond("cond", 0, mutex, cond_ok_option));
    cond_result("create with a bad attr", syscall_create_cond("cond", BAD_ATTR, mutex, NULL));
    cond_result("create with an unknown mutex", syscall_create_cond("cond", 0, NO_OBJECT, NULL));
    cond_result("create with a bad attr and an unknown mutex", syscall_create_cond("cond", BAD_ATTR, NO_OBJECT, NULL));
    cond_result("create with an option size above the struct", syscall_create_cond("cond", 0, mutex, cond_big_option));
    cond_result("create with an option size above the struct and a bad attr", syscall_create_cond("cond", BAD_ATTR, mutex, cond_big_option));
    cond_result("create with an option size above the struct and an unknown mutex", syscall_create_cond("cond", 0, NO_OBJECT, cond_big_option));

    // Lightweight conditions
    lw_cond_result("lw create", syscall_create_lw_cond(&lw_cond, "cond", 0, &(CreateLwCondBlock){ &lw_mutex, NULL }));
    lw_cond_result("lw create with an option of size 4", syscall_create_lw_cond(&lw_cond, "cond", 0, &(CreateLwCondBlock){ &lw_mutex, cond_ok_option }));
    lw_cond_result("lw create with an option size above the struct", syscall_create_lw_cond(&lw_cond, "cond", 0, &(CreateLwCondBlock){ &lw_mutex, cond_big_option }));
    lw_cond_result("lw create with a bad attr", syscall_create_lw_cond(&lw_cond, "cond", BAD_ATTR, &(CreateLwCondBlock){ &lw_mutex, NULL }));

    // Threads
    thread_result("create a thread", syscall_create_thread("thread", thread_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, &plain));
    CreateThreadBlock block = plain;
    block.cpu_affinity_mask = BAD_AFFINITY;
    thread_result("create with a bad affinity", syscall_create_thread("thread", thread_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, &block));
    thread_result("create with a data entry", syscall_create_thread("thread", (SceKernelThreadEntry)data_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, &plain));
    thread_result("create with a bad affinity and a data entry", syscall_create_thread("thread", (SceKernelThreadEntry)data_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, &block));
    thread_result("call create with a bad affinity", sceKernelCreateThread("thread", thread_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, BAD_AFFINITY, NULL));
    thread_result("call create with a data entry", sceKernelCreateThread("thread", (SceKernelThreadEntry)data_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, 0, NULL));
    thread_result("call create with a bad affinity and a data entry", sceKernelCreateThread("thread", (SceKernelThreadEntry)data_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, BAD_AFFINITY, NULL));
    block = plain;
    block.option = thread_big_option;
    thread_result("create with a bad option size", syscall_create_thread("thread", thread_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, &block));
    block.cpu_affinity_mask = BAD_AFFINITY;
    thread_result("create with a bad option size and a bad affinity", syscall_create_thread("thread", thread_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, &block));
    block.cpu_affinity_mask = 0;
    block.option = unmapped;
    thread_result("create with an unmapped option", syscall_create_thread("thread", thread_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, &block));
    block.cpu_affinity_mask = BAD_AFFINITY;
    thread_result("create with an unmapped option and a bad affinity", syscall_create_thread("thread", thread_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, &block));

    // The thread start
    const SceUID thread = sceKernelCreateThread("thread", thread_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, 0, NULL);
    PRINT("create the thread to start", test_created(thread));
    char args[16] = { 0 };
    PRINT("start with a size above the stack", syscall_start_thread(thread, 0x100000, args));
    PRINT("start with a size above the stack and an unmapped argp", syscall_start_thread(thread, 0x100000, unmapped));
    PRINT("start with an unmapped argp", syscall_start_thread(thread, sizeof(args), unmapped));
    PRINT("start with thread 0 and an unmapped argp", syscall_start_thread(0, sizeof(args), unmapped));
    PRINT("start with an unknown thread and an unmapped argp", syscall_start_thread(NO_OBJECT, sizeof(args), unmapped));
    PRINT("start with a NULL argp and a size", syscall_start_thread(thread, sizeof(args), NULL));
    sceKernelWaitThreadEnd(thread, NULL, NULL);
    sceKernelDeleteThread(thread);

    // Unmapped pointers go last, since an implementation may fault on them
    cond_result("create with an unmapped option", syscall_create_cond("cond", 0, mutex, unmapped));
    cond_result("create with an unmapped option, a bad attr and an unknown mutex", syscall_create_cond("cond", BAD_ATTR, NO_OBJECT, unmapped));
    cond_result("create with a NULL name", syscall_create_cond(NULL, 0, mutex, NULL));
    cond_result("create with a NULL name and an unknown mutex", syscall_create_cond(NULL, 0, NO_OBJECT, NULL));
    cond_result("create with an unmapped name", syscall_create_cond(unmapped, 0, mutex, NULL));
    cond_result("create with an unmapped name and an unknown mutex", syscall_create_cond(unmapped, 0, NO_OBJECT, NULL));

    CreateLwCondBlock lw = { NULL, NULL };
    lw_cond_result("lw create with a NULL name and a NULL mutex", syscall_create_lw_cond(&lw_cond, NULL, 0, &lw));
    lw.lw_mutex = &lw_mutex;
    lw_cond_result("lw create with a NULL name", syscall_create_lw_cond(&lw_cond, NULL, 0, &lw));
    lw.lw_mutex = NULL;
    lw_cond_result("lw create with a NULL mutex", syscall_create_lw_cond(&lw_cond, "cond", 0, &lw));
    lw_cond_result("lw create with an unmapped name and a NULL mutex", syscall_create_lw_cond(&lw_cond, unmapped, 0, &lw));
    lw.lw_mutex = (SceKernelLwMutexWork *)unmapped;
    lw_cond_result("lw create with an unmapped mutex", syscall_create_lw_cond(&lw_cond, "cond", 0, &lw));
    lw_cond_result("lw create with an unmapped mutex and a NULL name", syscall_create_lw_cond(&lw_cond, NULL, 0, &lw));
    lw_cond_result("lw create with an unmapped mutex and a bad attr", syscall_create_lw_cond(&lw_cond, "cond", BAD_ATTR, &lw));
    lw.lw_mutex = &lw_mutex;
    lw.option = unmapped;
    lw_cond_result("lw create with an unmapped option", syscall_create_lw_cond(&lw_cond, "cond", 0, &lw));
    lw.option = NULL;
    lw_cond_result("lw create with a NULL work area", syscall_create_lw_cond(NULL, "cond", 0, &lw));
    lw_cond_result("lw create with a NULL block", syscall_create_lw_cond(&lw_cond, "cond", 0, NULL));
    lw_cond_result("lw create with an unmapped block", syscall_create_lw_cond(&lw_cond, "cond", 0, unmapped));

    thread_result("create with an unreadable name", syscall_create_thread(unmapped, thread_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, &plain));
    block = plain;
    block.option = thread_big_option;
    thread_result("create with an unreadable name and a bad option size", syscall_create_thread(unmapped, thread_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, &block));
    thread_result("create with a NULL name", syscall_create_thread(NULL, thread_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, &plain));
    thread_result("create with a NULL block", syscall_create_thread("thread", thread_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, NULL));
    thread_result("create with an unmapped block", syscall_create_thread("thread", thread_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, unmapped));
    thread_result("create with an unmapped block and an unreadable name", syscall_create_thread(unmapped, thread_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, unmapped));

    sceKernelDeleteLwMutex(&lw_mutex);
    sceKernelDeleteMutex(mutex);
    test_exit();
    return 0;
}
