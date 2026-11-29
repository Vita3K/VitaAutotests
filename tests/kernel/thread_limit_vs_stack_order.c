// Which error a thread create gives when both the thread limit and the memory for its stack are
// used up. Dormant threads with 0x1000 byte stacks are created until a create fails. Then 1 MiB
// blocks, 64 KiB blocks and 4 KiB blocks of USER_RW memory are allocated until each size fails. The
// cases, with nothing printed while the memory is full, since printing may need memory:
// - the error that ended the creates, before the memory is used
// - a create with the limit reached and the memory full
// - the same create after one 1 MiB block was freed, which has room for the stack again
// - the same create after all blocks and threads were freed, as a control
// The results are kept and printed after the blocks are freed.
//
// On a PS Vita TV on firmware 3.65 the creates end with 0x8002450D. The stack block is allocated
// before the limit is checked, so with the memory full the create gives 0x80024302. With room for
// the stack the limit error 0x8002450D comes back. After everything was freed the create works.
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define THREAD_CAP 256
#define BLOCK_CAP 4096
#define KIB 1024

// Two more entries for the creates after the initial loop
static SceUID threads[THREAD_CAP + 2];
static SceUID blocks[BLOCK_CAP];
static int block_count;

static int entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0;
}

static SceUID create_thread(void) {
    return sceKernelCreateThread("limit", entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x1000, 0, 0, NULL);
}

// Allocates blocks of size until one fails
static void fill(SceSize size) {
    while (block_count < BLOCK_CAP) {
        const SceUID block = sceKernelAllocMemBlock("fill", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, size, NULL);
        if (block < 0)
            break;
        blocks[block_count++] = block;
    }
}

int main(void) {
    int thread_count = 0, limit_error = 0;
    while (thread_count < THREAD_CAP) {
        const SceUID thread = create_thread();
        if (thread < 0) {
            limit_error = thread;
            break;
        }
        threads[thread_count++] = thread;
    }

    fill(1024 * KIB);
    const int first_big = block_count > 0 ? blocks[0] : -1;
    fill(64 * KIB);
    fill(4 * KIB);
    const SceUID full_create = create_thread();
    if (full_create >= 0)
        threads[thread_count++] = full_create;

    int freed_result = -1, after_free = 0;
    if (first_big >= 0) {
        freed_result = sceKernelFreeMemBlock(first_big);
        blocks[0] = -1;
        after_free = create_thread();
        if (after_free >= 0)
            threads[thread_count++] = after_free;
    }

    for (int i = 0; i < block_count; i++) {
        if (blocks[i] >= 0)
            sceKernelFreeMemBlock(blocks[i]);
    }
    PRINT("the error that ended the creates", limit_error);
    PRINT("create with the limit reached and the memory full", full_create >= 0 ? 0 : full_create);
    PRINT("free a 1 MiB block", freed_result);
    PRINT("create with the limit reached and room for the stack", after_free >= 0 ? 0 : after_free);

    for (int i = 0; i < thread_count; i++)
        sceKernelDeleteThread(threads[i]);
    const SceUID control = create_thread();
    PRINT("create after everything was freed", test_created(control));
    if (control >= 0)
        sceKernelDeleteThread(control);

    test_exit();
    return 0;
}
