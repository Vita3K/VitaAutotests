// Whether a create call reads the name the app gives it before or after it checks its other
// arguments. Each case gives a name at an address no block maps, the base of a 64 KiB USER_RW
// block freed right before the call, together with one other bad argument. A name read first fails
// with 0x80022005 (INVALID_MEMORY_ACCESS), an argument checked first fails with its own error. The
// cases:
// - sceKernelAllocMemBlock with the type 0xDEADBEEF, with a size of 0x1234, and with an option
//   whose size word is 0x10
// - sceKernelOpenMemBlock with the flags 0xFFFF
// - sceKernelCreateThread with an option whose size word is 0x100, with the priority 0x1000, and
//   with a stack size of 0
// - a semaphore with the attribute 0x80000000, and with an initial count above the maximum
// - a mutex and an event flag with the attribute 0x80000000
// - a condition variable with the mutex UID 0
// - a lightweight mutex with a work area 4 bytes off its 8 byte alignment, and with the attribute
//   0x80000000
// - a lightweight condition variable with no lightweight mutex work area
// - last, sceKernelCreateThread with a NULL name and the option whose size word is 0x100
// Each case prints the result and deletes what a create made anyway. The test also prints whether
// every name address was the base of a block it made and freed, which then was in no block.
//
// On a PS Vita TV on firmware 3.65 sceKernelAllocMemBlock checks the type, with 0x80024702
// (ILLEGAL_BLOCK_TYPE), and the size, with 0x80024B05 (ILLEGAL_MEMBLOCK_SIZE), before the name,
// and the name before the option. sceKernelOpenMemBlock checks the flags first, with 0x80020005
// (INVALID_ARGUMENT). Every thread, semaphore, mutex, event flag and condition variable case
// fails on the name with 0x80022005, and so does the thread with a NULL name and a bad option
// size. The lightweight mutex checks its work area alignment, with 0x80020007 (ILLEGAL_ALIGNMENT),
// and its attribute, with 0x8002000E (ILLEGAL_ATTR), before the name. The lightweight condition
// variable with no lightweight mutex work area fails with 0x80022005. Every name address was in
// no block.
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define KIB 0x400
#define BAD_ATTR 0x80000000

static SceKernelLwMutexWork lw_mutex __attribute__((aligned(8)));
static SceKernelLwCondWork lw_cond __attribute__((aligned(8)));
static char lw_mutex_off[sizeof(SceKernelLwMutexWork) + 8] __attribute__((aligned(8)));

static int entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0;
}

// Whether every address unmapped() gave was the base of a block it made and freed, which then
// was in no block
static int setup_ok = 1;

// Allocates a block and frees it, and returns its base, which is in no block until the next
// allocation
static const char *unmapped(void) {
    const SceUID block
        = sceKernelAllocMemBlock("name order", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 64 * KIB, NULL);
    void *base = NULL;
    if (block < 0 || sceKernelGetMemBlockBase(block, &base) != 0 || !base
        || sceKernelFreeMemBlock(block) != 0 || sceKernelFindMemBlockByAddr(base, 0) >= 0)
        setup_ok = 0;
    return base;
}

static void print_block(const char *label, SceUID uid) {
    PRINT(label, test_created(uid));
    if (uid >= 0)
        sceKernelFreeMemBlock(uid);
}

static void print_thread(const char *label, SceUID uid) {
    PRINT(label, test_created(uid));
    if (uid >= 0)
        sceKernelDeleteThread(uid);
}

typedef struct ThreadOpt {
    SceSize size;
    SceUInt32 attr;
} ThreadOpt;

int main(void) {
    SceKernelAllocMemBlockOpt small_opt = { .size = 0x10 };
    const char *name = unmapped();
    print_block("alloc: a bad type", sceKernelAllocMemBlock(name, 0xDEADBEEF, 4 * KIB, NULL));
    name = unmapped();
    print_block("alloc: a bad size", sceKernelAllocMemBlock(name, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x1234, NULL));
    name = unmapped();
    print_block("alloc: a bad option size",
        sceKernelAllocMemBlock(name, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, &small_opt));
    name = unmapped();
    print_block("open block: bad flags", sceKernelOpenMemBlock(name, 0xFFFF));

    ThreadOpt big_opt = { .size = 0x100 };
    name = unmapped();
    print_thread("thread: a bad option size",
        sceKernelCreateThread(name, entry, 0x10000100, 0x4000, 0, 0, (SceKernelThreadOptParam *)&big_opt));
    name = unmapped();
    print_thread("thread: a bad priority", sceKernelCreateThread(name, entry, 0x1000, 0x4000, 0, 0, NULL));
    name = unmapped();
    print_thread("thread: a stack size of 0", sceKernelCreateThread(name, entry, 0x10000100, 0, 0, 0, NULL));

    name = unmapped();
    SceUID uid = sceKernelCreateSema(name, BAD_ATTR, 0, 1, NULL);
    PRINT("semaphore: a bad attribute", test_created(uid));
    if (uid >= 0)
        sceKernelDeleteSema(uid);
    name = unmapped();
    uid = sceKernelCreateSema(name, 0, 2, 1, NULL);
    PRINT("semaphore: a count above the maximum", test_created(uid));
    if (uid >= 0)
        sceKernelDeleteSema(uid);
    name = unmapped();
    uid = sceKernelCreateMutex(name, BAD_ATTR, 0, NULL);
    PRINT("mutex: a bad attribute", test_created(uid));
    if (uid >= 0)
        sceKernelDeleteMutex(uid);
    name = unmapped();
    uid = sceKernelCreateEventFlag(name, BAD_ATTR, 0, NULL);
    PRINT("event flag: a bad attribute", test_created(uid));
    if (uid >= 0)
        sceKernelDeleteEventFlag(uid);
    name = unmapped();
    uid = sceKernelCreateCond(name, 0, 0, NULL);
    PRINT("condition variable: the mutex UID 0", test_created(uid));
    if (uid >= 0)
        sceKernelDeleteCond(uid);

    name = unmapped();
    int result = sceKernelCreateLwMutex((SceKernelLwMutexWork *)(lw_mutex_off + 4), name, 0, 0, NULL);
    PRINT("lightweight mutex: a work area off its alignment", result);
    if (result == 0)
        sceKernelDeleteLwMutex((SceKernelLwMutexWork *)(lw_mutex_off + 4));
    name = unmapped();
    result = sceKernelCreateLwMutex(&lw_mutex, name, BAD_ATTR, 0, NULL);
    PRINT("lightweight mutex: a bad attribute", result);
    if (result == 0)
        sceKernelDeleteLwMutex(&lw_mutex);
    name = unmapped();
    result = sceKernelCreateLwCond(&lw_cond, name, 0, NULL, NULL);
    PRINT("lightweight condition variable: no lightweight mutex", result);
    if (result == 0)
        sceKernelDeleteLwCond(&lw_cond);
    PRINT("every name address was a freed block's base in no block", setup_ok);

    // Last, so a crash on a NULL name keeps the other results
    print_thread("thread: a NULL name and a bad option size",
        sceKernelCreateThread(NULL, entry, 0x10000100, 0x4000, 0, 0, (SceKernelThreadOptParam *)&big_opt));

    test_exit();
    return 0;
}
