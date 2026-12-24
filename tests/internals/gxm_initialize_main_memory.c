// The main memory sceGxmInitialize takes, to the page. The test keeps a 4 MiB USER_RW block aside,
// fills the rest of main memory with USER_RW blocks of 16 MiB, 1 MiB, 64 KiB and 4 KiB until each
// size is refused, frees the 4 MiB block, and initializes and terminates libgxm once, so the kernel
// takes the pages its own objects need, which it keeps. libgxm is initialized with the default
// parameter buffer size and no display queue callback. The free memory is the biggest USER_RW block
// that fits, found page by page with one probe block live at a time. The test prints:
// - the KiB of main memory the initialize takes, and whether the terminate gives them back
// - the same for a second initialize and terminate
// Everything is freed at the end.
//
// On a PS Vita TV on firmware 3.65 each initialize takes 2048 KiB of main memory and each terminate
// gives all of it back.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000
#define ASIDE (4 * MIB)
#define MAX_FILL 96

static SceUID fill_blocks[MAX_FILL];
static int fill_count;

static SceUID alloc_rw(const char *name, SceSize size) {
    return sceKernelAllocMemBlock(name, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, size, NULL);
}

// Makes blocks of size until one is refused
static void fill(SceSize size) {
    while (fill_count < MAX_FILL) {
        const SceUID block = alloc_rw("fill", size);
        if (block < 0)
            return;
        fill_blocks[fill_count++] = block;
    }
}

// The biggest USER_RW block that fits, to the page, with one probe block live at a time
static SceSize biggest_block(void) {
    SceSize low = 0, high = ASIDE + MIB;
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

static int initialize(void) {
    SceGxmInitializeParams params = { 0 };
    params.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    return sceGxmInitialize(&params);
}

int main(void) {
    const SceUID aside = alloc_rw("aside", ASIDE);
    fill(16 * MIB);
    fill(MIB);
    fill(64 * KIB);
    fill(4 * KIB);
    const int free_aside = sceKernelFreeMemBlock(aside);
    const int warm_up_init = initialize();
    const int warm_up_terminate = sceGxmTerminate();

    const SceSize before = biggest_block();
    const int initialized = initialize();
    const SceSize initialized_size = biggest_block();
    const int terminated = sceGxmTerminate();
    const SceSize terminated_size = biggest_block();
    const int initialized_again = initialize();
    const SceSize again_size = biggest_block();
    const int terminated_again = sceGxmTerminate();
    const SceSize again_terminated_size = biggest_block();
    for (int i = 0; i < fill_count; i++)
        sceKernelFreeMemBlock(fill_blocks[i]);

    PRINT("make the 4 MiB block kept aside", test_created(aside));
    PRINT("the fill got some blocks", fill_count > 0);
    PRINT("the fill stayed under its block limit", fill_count < MAX_FILL);
    PRINT("free the 4 MiB block", free_aside);
    PRINT("the warm up initialize", warm_up_init);
    PRINT("the warm up terminate", warm_up_terminate);
    PRINT("the biggest block that fits is over 3 MiB", before > 3 * MIB);
    PRINT("initialize", initialized);
    PRINT("KiB of main memory it takes", (before - initialized_size) / KIB);
    PRINT("terminate", terminated);
    PRINT("after it, the free memory is the same", terminated_size == before);
    PRINT("initialize again", initialized_again);
    PRINT("KiB of main memory it takes again", (before - again_size) / KIB);
    PRINT("terminate again", terminated_again);
    PRINT("after it, the free memory is the same", again_terminated_size == before);
    test_exit();
    return 0;
}
