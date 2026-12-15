// The argument checks of sceKernelAllocMemBlockForVM: the name, the whole number of MiB and the
// 16 MiB ceiling. The cases:
// - 17 MiB + 4 KiB, with a valid name
// - a NULL name with 4 KiB
// - a NULL name with 17 MiB
// - a NULL name with 17 MiB + 4 KiB
// - a 16 MiB block after the refused calls, freed at once
// The last case comes after the NULL name cases, since it checks that they took no quota.
//
// On a PS Vita TV on firmware 3.65 17 MiB + 4 KiB with a valid name gives 0x80024B05
// (ILLEGAL_MEMBLOCK_SIZE). Every NULL name gives 0x80020006 (ILLEGAL_ADDR), whatever the size. A
// 16 MiB block is made after the refused calls and freed.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB ((SceSize)0x100000)

// vitasdk has a stub for it but no prototype
int sceKernelFreeMemBlockForVM(SceUID uid);

// Allocates with a NULL name and prints the result, freeing the block if a wrong implementation made one
static void alloc_null_name(const char *label, SceSize size) {
    const SceUID block = sceKernelAllocMemBlockForVM(NULL, size);
    PRINT(label, test_created(block));
    if (block >= 0)
        sceKernelFreeMemBlockForVM(block);
}

int main(void) {
    // A valid name with a size past the ceiling that is not a whole number of MiB
    SceUID block = sceKernelAllocMemBlockForVM("vm order", 17 * MIB + 4 * KIB);
    PRINT("allocate 17 MiB + 4 KiB with a valid name", test_created(block));
    if (block >= 0)
        sceKernelFreeMemBlockForVM(block);

    // A NULL name gives its error before the size is checked
    alloc_null_name("allocate with a NULL name and 4 KiB", 4 * KIB);
    alloc_null_name("allocate with a NULL name and 17 MiB", 17 * MIB);
    alloc_null_name("allocate with a NULL name and 17 MiB + 4 KiB", 17 * MIB + 4 * KIB);

    // The refused calls took no quota, so a 16 MiB block fits
    block = sceKernelAllocMemBlockForVM("vm order", 16 * MIB);
    PRINT("allocate 16 MiB after the refused calls", test_created(block));
    if (block >= 0)
        PRINT("free it at once", sceKernelFreeMemBlockForVM(block));

    test_exit();
    return 0;
}
