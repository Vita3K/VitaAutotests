// Three SceSysmem calls that no other test uses: sceKernelCheckModelCapability,
// sceKernelGetSubbudgetInfo and sceKernelAllocUnmapMemBlock. The cases:
// - sceKernelCheckModelCapability for the bits 7 and 10, whether the result is 0 or 1, then for
//   other bits 0, 1, 6, 8, 9, 11, 31 and for -1 and 32
// - sceKernelGetSubbudgetInfo for the ids 0, 1, 2 and -1 with a struct of size 0xC, for the id 0
//   with the sizes 0, 8, 0x10 and a NULL pointer. A result of 0 also prints whether the free size
//   is not above the total, and whether the call changed words after the struct.
// - sceKernelAllocUnmapMemBlock with a NULL name and with a size of 0x1000. Both sizes are chosen
//   to fail, so no block is made, and a block that is made anyway is freed.
//
// On a PS Vita TV on firmware 3.65 sceKernelCheckModelCapability takes only the bits 7 and 10, giving
// 0 or 1 for them, and fails with 0x80020005 (SCE_KERNEL_ERROR_INVALID_ARGUMENT) for any other
// argument. sceKernelGetSubbudgetInfo fails with 0x80020012 for every argument when the debug
// switch it checks first is off, as on a retail unit, before it reads its arguments. sceKernelAllocUnmapMemBlock
// with a NULL name fails with 0x80020006 (SCE_KERNEL_ERROR_ILLEGAL_ADDR) and with a size of 0x1000
// with 0x80024B05 (SCE_KERNEL_ERROR_ILLEGAL_MEMBLOCK_SIZE), the same as the call for code.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define MARKER 0xA5A5A5A5

// vitasdk has stubs for these, and only newer headers have prototypes
int sceKernelCheckModelCapability(int bit);
SceUID sceKernelAllocUnmapMemBlock(const char *name, SceSize size);
// The test passes ids and struct sizes that the newer prototype's types don't allow, so it calls the
// import by a name of its own
int get_subbudget_info(int id, void *info) __asm__("sceKernelGetSubbudgetInfo");

// What sceKernelGetSubbudgetInfo takes, with words after it to show a write past the struct
typedef struct Subbudget {
    SceSize size;
    SceSize total;
    SceSize free;
    SceUInt32 after[5];
} Subbudget;

static void fill(Subbudget *info, SceSize size) {
    info->size = size;
    info->total = MARKER;
    info->free = MARKER;
    for (int i = 0; i < 5; i++)
        info->after[i] = MARKER;
}

static int after_changed(const Subbudget *info) {
    for (int i = 0; i < 5; i++)
        if (info->after[i] != MARKER)
            return 1;
    return 0;
}

static void model_bit(int bit) {
    const int result = sceKernelCheckModelCapability(bit);
    PRINTF(result, "model capability, bit %d", bit);
}

static void subbudget(const char *label, int id, SceSize size) {
    Subbudget info;
    fill(&info, size);
    const int result = get_subbudget_info(id, &info);
    PRINTF(result, "%s", label);
    if (result == 0) {
        PRINTF(info.free <= info.total, "%s: the free size is not above the total", label);
        PRINTF(after_changed(&info), "%s: words after the struct changed", label);
    }
}

int main(void) {
    for (int bit = 7; bit <= 10; bit += 3) {
        const int result = sceKernelCheckModelCapability(bit);
        PRINTF(result == 0 || result == 1, "model capability, bit %d is 0 or 1", bit);
    }
    static const int others[] = { 0, 1, 6, 8, 9, 11, 31, 32, -1 };
    for (unsigned int i = 0; i < sizeof(others) / sizeof(others[0]); i++)
        model_bit(others[i]);

    subbudget("subbudget, id 0", 0, 0xC);
    subbudget("subbudget, id 1", 1, 0xC);
    subbudget("subbudget, id 2", 2, 0xC);
    subbudget("subbudget, id -1", -1, 0xC);
    subbudget("subbudget, id 0, size 0", 0, 0);
    subbudget("subbudget, id 0, size 8", 0, 8);
    subbudget("subbudget, id 0, size 0x10", 0, 0x10);
    PRINT("subbudget, id 0, a NULL pointer", get_subbudget_info(0, NULL));

    SceUID block = sceKernelAllocUnmapMemBlock(NULL, 0x100000);
    PRINT("unmap block, a NULL name", test_created(block));
    if (block >= 0)
        sceKernelFreeMemBlock(block);
    block = sceKernelAllocUnmapMemBlock("unmap", 0x1000);
    PRINT("unmap block, a size of 0x1000", test_created(block));
    if (block >= 0)
        sceKernelFreeMemBlock(block);
    test_exit();
    return 0;
}
