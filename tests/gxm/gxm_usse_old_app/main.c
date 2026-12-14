// The program gxm_usse_old_app_size runs with sceAppMgrLoadExec. The build sets the version word of
// its process parameters to 0x02000081, so it runs as an app made for system software 2.00. It prints
// the rest of that test's output, see gxm_usse_old_app_size.c for the cases.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000

// The lines go after those the test printed before it ran this program
char test_output_path[128] = TEST_OUTPUT_DIR "/gxm_usse_old_app_size.txt";
const char *test_name = "gxm_usse_old_app_size";

// The calls of one USSE kind
typedef struct Kind {
    const char *name;
    int (*map)(void *base, SceSize size, unsigned int *offset);
    int (*unmap)(void *base);
} Kind;

static const Kind kinds[] = {
    { "vertex", sceGxmMapVertexUsseMemory, sceGxmUnmapVertexUsseMemory },
    { "fragment", sceGxmMapFragmentUsseMemory, sceGxmUnmapFragmentUsseMemory },
};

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
static void map_once(const Kind *kind, const char *label, void *base, SceSize size) {
    unsigned int offset = 0;
    const int mapped = kind->map(base, size, &offset);
    PRINTF(mapped, "%s USSE: %s", kind->name, label);
    if (mapped == 0)
        PRINTF(kind->unmap(base), "%s USSE: %s: unmap it", kind->name, label);
}

int main(void) {
    PRINT("initialize libgxm", initialize());

    const SceUID block = sceKernelAllocMemBlock("gxm", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 16 * MIB, NULL);
    void *base = NULL;
    const int based = block < 0 ? block : sceKernelGetMemBlockBase(block, &base);
    PRINT("allocate a 16 MiB block", based);
    if (block >= 0 && based == 0) {
        char *const start = base;
        for (unsigned int i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++) {
            const Kind *kind = &kinds[i];
            map_once(kind, "8 MiB", start, 8 * MIB);
            map_once(kind, "8 MiB and 4 KiB", start, 8 * MIB + 4 * KIB);
            map_once(kind, "9 MiB", start, 9 * MIB);
            map_once(kind, "the whole 16 MiB", start, 16 * MIB);
            map_once(kind, "9 MiB from an unaligned base", start + 0x100, 9 * MIB);
            PRINTF(kind->map(start, 9 * MIB, NULL), "%s USSE: 9 MiB with a NULL offset", kind->name);
            map_once(kind, "4 KiB", start, 4 * KIB);
        }
    }
    if (block >= 0)
        PRINT("free the block", sceKernelFreeMemBlock(block));
    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
