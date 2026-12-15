// Which record a USSE unmap removes when sceGxmMapMemory and a USSE map share a base and another
// USSE mapping of that kind sits higher in the block. Each case runs on a fresh 64 KiB USER_RW
// block, nothing reads or writes it, and every call prints its code. sceGxmMapMemory maps the whole
// 64 KiB and a USSE map is 4 KiB. The cases, for the vertex and the fragment kind:
// - a USSE map 32 KiB into the block, then sceGxmMapMemory at the base, then a USSE map at the
//   base. So the sceGxmMapMemory mapping at the base is made before the USSE one there. Then unmap
//   the USSE base, unmap the memory base, unmap the USSE base again, unmap the USSE map 32 KiB in,
//   and one more unmap of each kind at the base to count what is left.
// After the first USSE unmap, after the memory unmap and at the end, a probe maps 4 KiB with
// sceGxmMapMemory 48 KiB into the block. That fails with 0x805B0017 (SCE_GXM_ERROR_DRIVER) while a
// sceGxmMapMemory mapping still covers it, and when it maps it is unmapped again. If a block can't
// be made the case prints a fixed line and skips the rest. Anything a case mapped is unmapped when
// it ends.
//
// On a PS Vita TV on firmware 3.65 the USSE unmap at the base removes the USSE mapping there, though
// the sceGxmMapMemory mapping at that base was made first. The probe fails with 0x805B0017 until
// sceGxmUnmapMemory, which works, and the second USSE unmap at the base gives 0x805B0017. The USSE
// map 32 KiB in unmaps with 0, the leftover unmaps give 0x805B0017 and the last probe maps. The
// vertex and fragment kinds do the same. With no higher USSE mapping, gxm_unmap_kind_mix shows the
// USSE unmap removing the earlier sceGxmMapMemory mapping instead.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define SIZE (64 * KIB)

#define RW (SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE)

typedef struct Block {
    SceUID uid;
    char *base;
} Block;

static void display_callback(const void *data) {
    (void)data;
}

static int initialize(void) {
    SceGxmInitializeParams init = { 0 };
    init.displayQueueMaxPendingCount = 2;
    init.displayQueueCallback = display_callback;
    init.displayQueueCallbackDataSize = 4;
    init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    return sceGxmInitialize(&init);
}

static Block alloc(void) {
    Block block = { .uid = sceKernelAllocMemBlock("gxm unmap list order",
                                                  SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, SIZE, NULL) };
    void *base = NULL;
    if (block.uid >= 0 && (sceKernelGetMemBlockBase(block.uid, &base) < 0 || !base)) {
        sceKernelFreeMemBlock(block.uid);
        block.uid = -1;
        base = NULL;
    }
    block.base = base;
    return block;
}

static int usse_map(int fragment, char *base) {
    SceUInt32 offset = 0;
    return fragment ? sceGxmMapFragmentUsseMemory(base, 4 * KIB, &offset)
                    : sceGxmMapVertexUsseMemory(base, 4 * KIB, &offset);
}

static int usse_unmap(int fragment, char *base) {
    return fragment ? sceGxmUnmapFragmentUsseMemory(base) : sceGxmUnmapVertexUsseMemory(base);
}

// Removes any mapping left at the base or 32 KiB into the block, then frees it. A free of a mapped block fails and
// leaves it allocated for good, so the unmaps come first.
static void free_block(Block block, char *high) {
    if (block.uid < 0)
        return;
    for (int i = 0; i < 4; i++) {
        sceGxmUnmapMemory(block.base);
        sceGxmUnmapVertexUsseMemory(block.base);
        sceGxmUnmapFragmentUsseMemory(block.base);
        sceGxmUnmapVertexUsseMemory(high);
        sceGxmUnmapFragmentUsseMemory(high);
    }
    sceKernelFreeMemBlock(block.uid);
}

// Maps 4 KiB 48 KiB into the block, and unmaps it if it mapped
static void probe(const char *label, Block block) {
    char *at = block.base + 48 * KIB;
    const int mapped = sceGxmMapMemory(at, 4 * KIB, RW);
    PRINTF(mapped, "%s: probe map", label);
    if (mapped == 0)
        PRINTF(sceGxmUnmapMemory(at), "%s: probe unmap", label);
}

// The USSE map 32 KiB in, sceGxmMapMemory at the base, the USSE map at the base, then the unmaps
static void order_case(const char *label, int fragment) {
    const Block block = alloc();
    if (block.uid < 0) {
        PRINTF(1, "%s: no block", label);
        return;
    }
    char *base = block.base;
    char *high = block.base + 32 * KIB;
    PRINTF(usse_map(fragment, high), "%s: map USSE 32 KiB in", label);
    PRINTF(sceGxmMapMemory(base, SIZE, RW), "%s: map memory", label);
    PRINTF(usse_map(fragment, base), "%s: map USSE at the base", label);
    PRINTF(usse_unmap(fragment, base), "%s: unmap USSE at the base", label);
    probe(label, block);
    PRINTF(sceGxmUnmapMemory(base), "%s: unmap memory", label);
    probe(label, block);
    PRINTF(usse_unmap(fragment, base), "%s: unmap USSE at the base again", label);
    PRINTF(usse_unmap(fragment, high), "%s: unmap USSE 32 KiB in", label);
    PRINTF(sceGxmUnmapMemory(base), "%s: unmap memory, leftover check", label);
    PRINTF(usse_unmap(fragment, base), "%s: unmap USSE at the base, leftover check", label);
    probe(label, block);
    free_block(block, high);
    PRINTF(0, "%s: done", label);
}

int main(void) {
    PRINT("initialize libgxm", initialize());
    order_case("vertex", 0);
    order_case("fragment", 1);
    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
