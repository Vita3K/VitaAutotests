// Shared by the cpu_data_abort_* tests. The worker of fetch_fault.h calls a function that loads from
// or stores to data_abort_address, which a test sets before the call.
#include "fetch_fault.h"

static volatile SceUInt32 *volatile data_abort_address;

__attribute__((unused)) static void data_abort_load(void) {
    fetch_r0 = *data_abort_address;
}

__attribute__((unused)) static void data_abort_store(void) {
    *data_abort_address = 0x5555;
}

// Does an LDREX and then a STREX of 0x5555 at data_abort_address
__attribute__((unused)) static void data_abort_exclusive(void) {
    SceUInt32 value, failed;
    __asm__ volatile("ldrex %0, [%2]\n\tstrex %1, %3, [%2]"
                     : "=&r"(value), "=&r"(failed)
                     : "r"(data_abort_address), "r"(0x5555)
                     : "memory");
}

// Does an LDREX at data_abort_address
__attribute__((unused)) static void data_abort_exclusive_load(void) {
    SceUInt32 value;
    __asm__ volatile("ldrex %0, [%1]" : "=r"(value) : "r"(data_abort_address) : "memory");
}

// Does an LDREX at the word that holds data_abort_address, which takes the reservation, and then a
// STREX of 0x5555 at data_abort_address
__attribute__((unused)) static void data_abort_exclusive_store(void) {
    volatile SceUInt32 *const word = (volatile SceUInt32 *)((SceUInt32)data_abort_address & ~3u);
    SceUInt32 value, failed;
    __asm__ volatile("ldrex %0, [%2]\n\tstrex %1, %4, [%3]"
                     : "=&r"(value), "=&r"(failed)
                     : "r"(word), "r"(data_abort_address), "r"(0x5555)
                     : "memory");
}

// Returns the base of a block that was allocated and freed
__attribute__((unused)) static void *data_abort_freed_base(void) {
    const SceUID block = sceKernelAllocMemBlock("freed", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x1000, NULL);
    PRINT("allocate the block", block > 0);
    void *base = NULL;
    PRINT("its base", sceKernelGetMemBlockBase(block, &base));
    PRINT("free it", sceKernelFreeMemBlock(block));
    PRINT("no block holds its base", sceKernelFindMemBlockByAddr(base, 0) < 0);
    return base;
}

#define DATA_ABORT_TRIES 16

// Returns the base of a 4 KiB USER_RW block whose next page is the base of a 4 KiB block that was
// allocated and freed, the way the _freed tests make their address. A first block whose next one
// isn't right after it stays allocated, so the next try goes elsewhere. Only the block given back
// stays at the end. Returns NULL if no try gives that layout, and ends the test with the error if
// a block can't be made.
__attribute__((unused)) static char *data_abort_block_before_a_freed_one(void) {
    SceUID held[DATA_ABORT_TRIES];
    int count = 0;
    char *found = NULL;
    while (count < DATA_ABORT_TRIES && !found) {
        const SceUID first = sceKernelAllocMemBlock("before", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x1000, NULL);
        const SceUID second = sceKernelAllocMemBlock("after", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x1000, NULL);
        // A block that isn't made fails the test, since only a layout without the freed block after
        // it is a skip
        if (first < 0 || second < 0) {
            PRINT("allocate the blocks", first < 0 ? first : second);
            test_exit();
        }
        void *first_base = NULL;
        void *second_base = NULL;
        sceKernelGetMemBlockBase(first, &first_base);
        sceKernelGetMemBlockBase(second, &second_base);
        sceKernelFreeMemBlock(second);
        if ((char *)second_base == (char *)first_base + 0x1000)
            found = first_base;
        else
            held[count++] = first;
    }
    for (int i = 0; i < count; i++)
        sceKernelFreeMemBlock(held[i]);
    return found;
}
