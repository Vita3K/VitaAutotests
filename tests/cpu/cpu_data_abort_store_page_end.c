// A word store in a worker, with the harness of fetch_fault.h, at the last 2 bytes of a 4 KiB block
// whose next page is the base of a block that was freed, so the store reaches into a page that isn't
// mapped.
//
// On a PS Vita TV on firmware 3.65 the store faults, so the output stops at "release the worker".
#include "data_abort.h"

int main(void) {
    // The worker comes first, so its stack doesn't take the freed page
    const SceUID worker = fetch_create_worker(fetch_worker);
    char *const base = data_abort_block_before_a_freed_one();
    if (!base) {
        test_skip("no block with a freed one right after it");
        return 0;
    }
    PRINT("create the worker", worker > 0);
    PRINT("no block holds the page after the block", sceKernelFindMemBlockByAddr(base + 0x1000, 0) < 0);
    data_abort_address = (SceUInt32 *)(base + 0xFFE);
    fetch_run(worker, (SceUInt32)data_abort_store);
    test_exit();
    return 0;
}
