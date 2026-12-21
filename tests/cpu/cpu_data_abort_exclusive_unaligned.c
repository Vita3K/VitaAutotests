// An LDREX and then a STREX of a word in a worker, with the harness of fetch_fault.h, at 1 byte
// past the base of a 4 KiB USER_RW block, an address that isn't a multiple of 4.
//
// On a PS Vita TV on firmware 3.65 the exclusive access faults, so the output stops at "release the worker".
#include "data_abort.h"

int main(void) {
    const SceUID worker = fetch_create_worker(fetch_worker);
    PRINT("create the worker", worker > 0);
    const SceUID block = sceKernelAllocMemBlock("exclusive", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x1000, NULL);
    PRINT("allocate the block", block > 0);
    void *base = NULL;
    PRINT("its base", sceKernelGetMemBlockBase(block, &base));
    data_abort_address = (SceUInt32 *)((char *)base + 1);
    fetch_run(worker, (SceUInt32)data_abort_exclusive);
    test_exit();
    return 0;
}
