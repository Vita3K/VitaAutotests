// Opens a block that sceGxmMapMemory already maps with sceKernelOpenMemBlock, and maps the opened
// block. The cases:
// - a 1 MiB USER_RW block with ENABLE_OPEN, mapped RW, then opened with 0x30 and with 0x10
// - each opened block mapped with its own flags, RW for 0x30 and READ for 0x10, and a word written
//   through the original read back through each opened block
// - the opened blocks unmapped first, then the original, then the opened blocks closed, then the
//   original freed
// - the same with a 1 MiB USER_RW_UNCACHE block, opened with 0x30 only
//
// On a PS Vita TV on firmware 3.65 a mapped block opens with 0x30 and 0x10, both opened blocks
// map, RW and READ, and both read the word written through the original. The same holds for the
// USER_RW_UNCACHE block with 0x30. Every unmap, close and free gives 0.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"

#define MIB 0x100000
#define ENABLE_OPEN 0x4000

#define RW (SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE)

// The option struct games pass, which ends at strBaseBlockName
typedef struct AllocOpt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUInt32 reserved;
    const char *baseBlockName;
} AllocOpt;

// The word written through the original each time, so a read of an older word cannot pass
static unsigned int stamp;

static SceUID alloc_openable(const char *name, SceUInt32 type) {
    AllocOpt opt = { .size = sizeof(opt), .attr = ENABLE_OPEN };
    return sceKernelAllocMemBlock(name, type, MIB, (SceKernelAllocMemBlockOpt *)&opt);
}

static char *base_of(SceUID block) {
    void *base = NULL;
    sceKernelGetMemBlockBase(block, &base);
    return base;
}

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

// Maps the opened block, then writes a new word through the original and reads it back through
// the opened block. Returns 1 when the map worked.
static int map_opened(const char *what, SceUInt32 flags, char *mine, char *theirs,
                      SceUInt32 attribs) {
    const int mapped = sceGxmMapMemory(theirs, MIB, attribs);
    PRINTF(mapped, "%s: map the block opened with 0x%x", what, flags);
    stamp++;
    *(volatile unsigned int *)mine = stamp;
    PRINTF(*(volatile unsigned int *)theirs == stamp,
           "%s: the block opened with 0x%x reads the word written through the original", what,
           flags);
    return mapped == 0;
}

// Maps the original RW, opens it, maps the opened blocks and then unmaps and closes all of them
static void open_mapped(const char *what, const char *name, SceUInt32 type, int read_only) {
    const SceUID original = alloc_openable(name, type);
    PRINTF(test_created(original), "%s: allocate the original", what);
    if (original < 0)
        return;
    char *const mine = base_of(original);
    const int original_mapped = sceGxmMapMemory(mine, MIB, RW);
    PRINTF(original_mapped, "%s: map the original with READ and WRITE", what);

    const SceUID rw = sceKernelOpenMemBlock(name, 0x30);
    PRINTF(test_created(rw), "%s: open the original with 0x30", what);
    SceUID ro = -1;
    if (read_only) {
        ro = sceKernelOpenMemBlock(name, 0x10);
        PRINTF(test_created(ro), "%s: open the original with 0x10", what);
    }

    char *theirs_rw = NULL, *theirs_ro = NULL;
    int rw_mapped = 0, ro_mapped = 0;
    if (rw >= 0) {
        theirs_rw = base_of(rw);
        rw_mapped = map_opened(what, 0x30, mine, theirs_rw, RW);
    }
    if (ro >= 0) {
        theirs_ro = base_of(ro);
        ro_mapped = map_opened(what, 0x10, mine, theirs_ro, SCE_GXM_MEMORY_ATTRIB_READ);
    }

    if (ro_mapped)
        PRINTF(sceGxmUnmapMemory(theirs_ro), "%s: unmap the block opened with 0x10", what);
    if (rw_mapped)
        PRINTF(sceGxmUnmapMemory(theirs_rw), "%s: unmap the block opened with 0x30", what);
    if (original_mapped == 0)
        PRINTF(sceGxmUnmapMemory(mine), "%s: unmap the original", what);

    if (ro >= 0)
        PRINTF(sceKernelCloseMemBlock(ro), "%s: close the block opened with 0x10", what);
    if (rw >= 0)
        PRINTF(sceKernelCloseMemBlock(rw), "%s: close the block opened with 0x30", what);
    PRINTF(sceKernelFreeMemBlock(original), "%s: free the original", what);
}

int main(void) {
    PRINT("initialize libgxm", initialize());

    char name[48];
    sceClibSnprintf(name, sizeof(name), "gxm open mapped rw %016llX",
                    (unsigned long long)sceKernelGetSystemTimeWide());
    open_mapped("USER_RW", name, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 1);

    sceClibSnprintf(name, sizeof(name), "gxm open mapped nc %016llX",
                    (unsigned long long)sceKernelGetSystemTimeWide());
    open_mapped("USER_RW_UNCACHE", name, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 0);

    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
