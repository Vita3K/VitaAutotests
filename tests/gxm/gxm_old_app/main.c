// The program gxm_map_old_app_overlap runs with sceAppMgrLoadExec. The build sets the version word of
// its process parameters to 0x02000081, so it runs as an app made for system software 2.00. It prints
// the rest of that test's output, see gxm_map_old_app_overlap.c for the cases.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000

#define RW (SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE)

// The lines go after those the test printed before it ran this program
char test_output_path[128] = TEST_OUTPUT_DIR "/gxm_map_old_app_overlap.txt";
const char *test_name = "gxm_map_old_app_overlap";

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

// Maps, prints the result and unmaps a mapping that worked, printing that too
static void map_once(const char *label, void *base, SceSize size) {
    const int mapped = sceGxmMapMemory(base, size, RW);
    PRINTF(mapped, "%s", label);
    if (mapped == 0)
        PRINTF(sceGxmUnmapMemory(base), "%s: unmap it", label);
}

int main(void) {
    PRINT("initialize libgxm", initialize());

    const SceUID block = sceKernelAllocMemBlock("gxm", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, MIB, NULL);
    void *base = NULL;
    sceKernelGetMemBlockBase(block, &base);
    char *const start = base;
    char *const mapping = start + 256 * KIB;

    PRINT("map the 64 KiB at 256 KiB", sceGxmMapMemory(mapping, 64 * KIB, RW));
    map_once("the same 64 KiB", mapping, 64 * KIB);
    map_once("32 KiB inside it", mapping + 16 * KIB, 32 * KIB);
    map_once("size 0 at its base", mapping, 0);
    map_once("size 0 inside it", mapping + 32 * KIB, 0);
    map_once("size 0 at its end", mapping + 64 * KIB, 0);
    map_once("96 KiB that start inside it", mapping + 32 * KIB, 96 * KIB);
    map_once("96 KiB that end inside it", mapping - 64 * KIB, 96 * KIB);
    map_once("128 KiB that end at its end", mapping - 64 * KIB, 128 * KIB);
    map_once("192 KiB that start before it and end after it", mapping - 64 * KIB, 192 * KIB);
    map_once("the whole block over it", start, MIB);
    map_once("the 64 KiB right before it", mapping - 64 * KIB, 64 * KIB);
    map_once("the 64 KiB right after it", mapping + 64 * KIB, 64 * KIB);
    PRINT("unmap the 64 KiB at 256 KiB", sceGxmUnmapMemory(mapping));
    map_once("the whole block after the unmap", start, MIB);

    // Size 0 mappings at a base with no other mapping
    char *const empty = start + 512 * KIB;
    PRINT("size 0 at 512 KiB", sceGxmMapMemory(empty, 0, RW));
    PRINT("size 0 at 512 KiB again", sceGxmMapMemory(empty, 0, RW));
    PRINT("64 KiB at 512 KiB over them", sceGxmMapMemory(empty, 64 * KIB, RW));
    PRINT("size 0 at 512 KiB once more", sceGxmMapMemory(empty, 0, RW));
    for (int i = 1; i <= 4; i++)
        PRINTF(sceGxmUnmapMemory(empty), "unmap at 512 KiB, time %d", i);

    PRINT("free the block", sceKernelFreeMemBlock(block));
    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
