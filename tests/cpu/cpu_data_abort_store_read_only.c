// A word store in a worker, with the harness of fetch_fault.h, to the base of a 4 KiB USER_MAIN_R
// block, which the app may only read.
//
// On a PS Vita TV on firmware 3.65 the store faults, so the output stops at "release the worker".
#include "data_abort.h"

int main(void) {
    const SceUID worker = fetch_create_worker(fetch_worker);
    PRINT("create the worker", worker > 0);
    const SceUID block = sceKernelAllocMemBlock("read only", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_R, 0x1000, NULL);
    PRINT("allocate the block", block > 0);
    void *base = NULL;
    PRINT("its base", sceKernelGetMemBlockBase(block, &base));
    data_abort_address = base;
    fetch_run(worker, (SceUInt32)data_abort_store);
    test_exit();
    return 0;
}
