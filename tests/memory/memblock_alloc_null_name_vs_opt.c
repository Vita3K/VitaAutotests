// Which check sceKernelAllocMemBlock makes first when the name is NULL and the option struct is
// bad. Each case passes a NULL name with a 4 KiB USER_RW block and an option struct whose fields
// other than size and attr are 0. Each case prints the result, and frees the block if the call made
// one. The cases:
// - a NULL name with an option struct whose size is 0x10
// - a NULL name with an option struct whose size is 0x14 and whose attr is 0x2 (HAS_PADDR)
//
// On a PS Vita TV on firmware 3.65 both give 0x80020006 (ILLEGAL_ADDR), so the NULL name is refused
// before the option struct is checked.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400

// Prints the result of an allocation with a NULL name, and frees the block if one was made
static void alloc_null_name(const char *label, SceKernelAllocMemBlockOpt *opt) {
    const SceUID block = sceKernelAllocMemBlock(NULL, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 4 * KIB, opt);
    PRINT(label, test_created(block));
    if (block >= 0)
        sceKernelFreeMemBlock(block);
}

int main(void) {
    // A readable option struct with size 0x10 and every other field 0
    SceKernelAllocMemBlockOpt small_opt = { 0 };
    small_opt.size = 0x10;
    alloc_null_name("NULL name, option size 0x10", &small_opt);

    // A readable option struct with size 0x14 and attr 0x2, the other fields 0
    SceKernelAllocMemBlockOpt attr_opt = { 0 };
    attr_opt.size = 0x14;
    attr_opt.attr = 0x2;
    alloc_null_name("NULL name, option size 0x14 with attr 0x2", &attr_opt);

    test_exit();
    return 0;
}
