// sceKernelGetMemBlockInfoByAddr and sceKernelGetMemBlockInfoByRange on an ENABLE_OPEN block and on
// the blocks opened from it. The originals are 1 MiB USER_RW, 1 MiB USER_RW with the PHYCONT
// attribute and 1 MiB USER_RW_UNCACHE. Each is opened with 0x30, and the USER_RW ones also with
// 0x10. The cases:
// - the original by address: the struct size, type, memory type, access and mapped size in KiB
// - each open: its result, then its info by address and by range at its base with the size of the
//   block, with the same fields, and whether its mapped base is the original's
// Each alias is closed after its info is read and before the next open, and each original is
// freed at the end of its case.
//
// On a PS Vita TV on firmware 3.65 every info call works and no opened block has the original's
// base. A 0x30 block reports the original's type, memory type, access and mapped size. A 0x10 block
// of a USER_RW original, PHYCONT or not, reports type 0x0C20D040 and access 4, with the original's
// memory type and mapped size.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000
#define ENABLE_OPEN 0x4000
#define BLOCK_NAME "alias info attrs"

// The option struct games pass, which ends at strBaseBlockName
typedef struct AllocOpt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUInt32 reserved;
    const char *baseBlockName;
} AllocOpt;

static void *base_of(SceUID block) {
    void *base = NULL;
    sceKernelGetMemBlockBase(block, &base);
    return base;
}

// Prints the fields of an info, and whether its mapped base is original_base when it isn't NULL
static void print_info(const char *label, const SceKernelMemBlockInfo *info, const void *original_base) {
    PRINTF(info->size, "%s: the struct size", label);
    PRINTF(info->type, "%s: the type", label);
    PRINTF(info->memoryType, "%s: the memory type", label);
    PRINTF(info->access, "%s: the access", label);
    PRINTF(info->mappedSize / KIB, "%s: the mapped size in KiB", label);
    if (original_base != NULL)
        PRINTF(info->mappedBase == original_base, "%s: the base is the original's", label);
}

// Opens the original with flags, reads the info of the alias by address and by range, closes it,
// then prints what was read
static void probe_open(const char *label, const SceKernelMemBlockInfo *original_info, int flags) {
    char text[128];
    char by_address[128];
    char by_range[128];
    sceClibSnprintf(text, sizeof(text), "%s, open with 0x%X", label, flags);
    sceClibSnprintf(by_address, sizeof(by_address), "%s, by address", text);
    sceClibSnprintf(by_range, sizeof(by_range), "%s, by range", text);

    const SceUID opened = sceKernelOpenMemBlock(BLOCK_NAME, flags);
    if (opened < 0) {
        PRINTF(test_created(opened), "%s: the result", text);
        return;
    }
    void *alias_base = base_of(opened);
    SceKernelMemBlockInfo addr_info = { .size = sizeof(addr_info) };
    const int addr_result = sceKernelGetMemBlockInfoByAddr(alias_base, &addr_info);
    SceKernelMemBlockInfo range_info = { .size = sizeof(range_info) };
    const int range_result = sceKernelGetMemBlockInfoByRange(alias_base, MIB, &range_info);
    sceKernelCloseMemBlock(opened);

    PRINTF(test_created(opened), "%s: the result", text);
    PRINTF(addr_result, "%s: the info by address result", text);
    if (addr_result >= 0)
        print_info(by_address, &addr_info, original_info->mappedBase);
    PRINTF(range_result, "%s: the info by range result", text);
    if (range_result >= 0)
        print_info(by_range, &range_info, original_info->mappedBase);
}

// Allocates an original of type with attr, prints its info, then probes each open flag
static void probe(const char *label, SceUInt32 type, SceUInt32 attr, const int *flags, int count) {
    AllocOpt opt = { .size = sizeof(opt), .attr = attr };
    const SceUID original = sceKernelAllocMemBlock(BLOCK_NAME, type, MIB, (SceKernelAllocMemBlockOpt *)&opt);
    PRINTF(test_created(original), "%s: allocate the original", label);
    if (original < 0)
        return;

    SceKernelMemBlockInfo original_info = { .size = sizeof(original_info) };
    const int original_result = sceKernelGetMemBlockInfoByAddr(base_of(original), &original_info);
    char original_label[64];
    sceClibSnprintf(original_label, sizeof(original_label), "%s original", label);
    PRINTF(original_result, "%s: the info by address result", original_label);
    if (original_result >= 0)
        print_info(original_label, &original_info, NULL);

    for (int i = 0; i < count; i++)
        probe_open(label, &original_info, flags[i]);

    sceKernelFreeMemBlock(original);
}

int main(void) {
    static const int rw_flags[] = { 0x30, 0x10 };
    static const int uncache_flags[] = { 0x30 };
    probe("rw", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, ENABLE_OPEN, rw_flags, 2);
    probe("phycont", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, ENABLE_OPEN | SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_PHYCONT, rw_flags, 2);
    probe("uncache", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, ENABLE_OPEN, uncache_flags, 1);
    test_exit();
    return 0;
}
