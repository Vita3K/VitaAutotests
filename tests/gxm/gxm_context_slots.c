// How many contexts libgxm holds at once. Each context gets the smallest ring buffers it takes, in
// one USER_RW_UNCACHE block mapped with READ for the VDM, vertex and fragment ring buffers and one
// block mapped as fragment USSE memory for the fragment USSE ring buffers, and host memory of 2 KiB
// in a static buffer. No scene starts, so the GPU never reads the ring buffers. A context that
// fails to be made gets host memory of its own, so a failed create can't touch a live context. The
// cases:
// - contexts made one after the other until one fails, up to 65, with how many were made and the
//   error of the one that failed
// - one context destroyed, a create in its place, and a create past the limit again
// - every context destroyed, with whether every destroy worked, then the same again with the
//   destroys in the other order
//
// On a PS Vita TV on firmware 3.65 64 contexts work at once and the 65th create fails with
// 0x805B0002 (OUT_OF_MEMORY). Once a context is destroyed a create works again, and one past the
// limit fails again. After every context is destroyed 64 work again.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000

#define LIMIT 64
#define HOST_SIZE SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE
#define VDM_SIZE (4 * KIB)
#define VERTEX_SIZE (32 * KIB)
#define FRAGMENT_SIZE (32 * KIB)
#define USSE_SIZE (4 * KIB)
#define RINGS_PER_CONTEXT (VDM_SIZE + VERTEX_SIZE + FRAGMENT_SIZE)

static char host_mem[LIMIT + 1][HOST_SIZE + 64] __attribute__((aligned(16)));
static SceGxmContext *contexts[LIMIT];

static char *rings_base, *usse_base;
static unsigned int usse_offset;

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

static char *alloc(SceUID *uid, SceSize size) {
    *uid = sceKernelAllocMemBlock("gxm context slots", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                  size, NULL);
    void *base = NULL;
    if (*uid >= 0)
        sceKernelGetMemBlockBase(*uid, &base);
    return base;
}

// Makes the context of a slot. The ring buffers are those of the slot modulo the limit and the host
// memory is that of the slot, so the slot past the limit has its own host memory.
static int create(int slot, SceGxmContext **context) {
    const int ring = slot % LIMIT;
    char *const rings = rings_base + ring * RINGS_PER_CONTEXT;
    SceGxmContextParams params = { 0 };
    params.hostMem = host_mem[slot];
    params.hostMemSize = HOST_SIZE;
    params.vdmRingBufferMem = rings;
    params.vdmRingBufferMemSize = VDM_SIZE;
    params.vertexRingBufferMem = rings + VDM_SIZE;
    params.vertexRingBufferMemSize = VERTEX_SIZE;
    params.fragmentRingBufferMem = rings + VDM_SIZE + VERTEX_SIZE;
    params.fragmentRingBufferMemSize = FRAGMENT_SIZE;
    params.fragmentUsseRingBufferMem = usse_base + ring * USSE_SIZE;
    params.fragmentUsseRingBufferMemSize = USSE_SIZE;
    params.fragmentUsseRingBufferOffset = usse_offset + ring * USSE_SIZE;
    return sceGxmCreateContext(&params, context);
}

// Makes contexts from slot 0 until one fails or the slot past the limit was tried
static void fill(const char *what) {
    int made = 0, error = 0;
    for (int slot = 0; slot <= LIMIT; slot++) {
        SceGxmContext *context = NULL;
        const int created = create(slot, &context);
        if (created != 0) {
            error = created;
            break;
        }
        if (slot < LIMIT)
            contexts[slot] = context;
        else
            sceGxmDestroyContext(context);
        made++;
    }
    PRINTF(made, "%s: contexts made", what);
    PRINTF(error, "%s: the error of the one that failed", what);
}

static void destroy_all(const char *what, int reverse) {
    int destroyed = 1;
    for (int i = 0; i < LIMIT; i++) {
        const int slot = reverse ? LIMIT - 1 - i : i;
        if (contexts[slot])
            destroyed &= sceGxmDestroyContext(contexts[slot]) == 0;
        contexts[slot] = NULL;
    }
    PRINTF(destroyed, "%s: every destroy works", what);
}

int main(void) {
    PRINT("initialize libgxm", initialize());

    SceUID rings_uid, usse_uid;
    rings_base = alloc(&rings_uid, 5 * MIB);
    usse_base = alloc(&usse_uid, 256 * KIB);
    PRINT("the ring buffer block", test_created(rings_uid) == 0 && rings_base != NULL);
    PRINT("the USSE block", test_created(usse_uid) == 0 && usse_base != NULL);
    if (rings_base == NULL || usse_base == NULL) {
        sceGxmTerminate();
        test_exit();
        return 0;
    }
    PRINT("map the ring buffers", sceGxmMapMemory(rings_base, 5 * MIB, SCE_GXM_MEMORY_ATTRIB_READ));
    PRINT("map the USSE ring buffers", sceGxmMapFragmentUsseMemory(usse_base, 256 * KIB, &usse_offset));

    fill("first round");

    // Destroying one context makes room for exactly one
    PRINT("destroy the context in slot 10", sceGxmDestroyContext(contexts[10]));
    contexts[10] = NULL;
    PRINT("create in its place", create(10, &contexts[10]));
    SceGxmContext *extra = NULL;
    PRINT("create past the limit again", create(LIMIT, &extra));
    if (extra)
        sceGxmDestroyContext(extra);

    destroy_all("first round", 0);
    fill("second round");
    destroy_all("second round", 1);

    PRINT("unmap the USSE ring buffers", sceGxmUnmapFragmentUsseMemory(usse_base));
    PRINT("unmap the ring buffers", sceGxmUnmapMemory(rings_base));
    sceKernelFreeMemBlock(usse_uid);
    sceKernelFreeMemBlock(rings_uid);
    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
