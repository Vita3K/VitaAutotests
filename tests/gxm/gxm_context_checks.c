// The order of the checks of sceGxmCreateContext. The valid parameters are 2 KiB of host memory in
// a static buffer, the VDM, vertex and fragment ring buffers at their default sizes in one 4 MiB
// USER_RW_UNCACHE block mapped with READ (the VDM ring buffer at the base, the fragment ring buffer
// 256 KiB in and the vertex ring buffer 1 MiB in), and the fragment USSE ring buffer at its default
// size in a block mapped as fragment USSE memory, with the offset of that map. Each case changes
// some of that, and each context that is made is destroyed. The cases:
// - the valid parameters, and a create before sceGxmInitialize with all zero parameters, with NULL
//   parameters and with a NULL context pointer
// - sizes and bases that fail two checks at once: host memory with a base 2 bytes in and size 0, a
//   NULL base and size 0, sizes of 2 and of 2 KiB plus 2 bytes, a VDM ring buffer size of 2 and of
//   4 KiB plus 2 bytes, a fragment USSE ring buffer size of 4 KiB less 2 and plus 2 bytes
// - two memories that fail one check each, to see which comes first: host memory of size 2 with a
//   NULL VDM ring buffer, a NULL VDM ring buffer with a fragment ring buffer of size 0, a VDM ring
//   buffer of size 0 with a NULL vertex ring buffer, and a NULL fragment ring buffer with a
//   fragment USSE ring buffer of size 0
// - the top byte of the fragment USSE ring buffer offset set to 0 to 10, and to 4 with the host
//   memory size 2 and with an overlap
// - ring buffers that touch end to start, overlap by 4 bytes in each pair of the VDM, vertex and
//   fragment ring buffers, and a fragment USSE ring buffer in the CPU memory of the VDM ring buffer
// - a NULL context pointer, with an overlap and with the valid parameters
//
// On a PS Vita TV on firmware 3.65 a create before sceGxmInitialize fails with 0x805B0000
// (UNINITIALIZED) whatever the parameters are. Each memory is checked in the order host memory, VDM ring
// buffer, vertex ring buffer, fragment ring buffer, fragment USSE ring buffer, and for one memory
// the NULL check comes first, then the base alignment, then the minimum size and then the size
// alignment. So host memory with a base 2 bytes in and size 0 gives 0x805B0005 (INVALID_ALIGNMENT),
// a NULL base with size 0 gives 0x805B0004 (INVALID_POINTER), a size of 2 gives 0x805B0003
// (INVALID_VALUE) and a size over the minimum that isn't a multiple of 4 gives INVALID_ALIGNMENT.
// Of two failing memories the earlier one gives its error. A top byte of 4 to 7 or 9 of the offset
// works and every other top byte gives INVALID_POINTER, after the memories and before the
// overlaps. Rings that touch work, an overlap of 4 bytes gives INVALID_VALUE in every pair, also for
// the fragment USSE ring buffer by its CPU memory, and it comes before the check of the NULL
// context pointer.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000

#define HOST_SIZE SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE
#define VDM_SIZE SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE
#define VERTEX_SIZE SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE
#define FRAGMENT_SIZE SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE
#define USSE_SIZE SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE

static char host_mem[HOST_SIZE + 64] __attribute__((aligned(16)));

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
    *uid = sceKernelAllocMemBlock("gxm context checks", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                  size, NULL);
    void *base = NULL;
    if (*uid >= 0)
        sceKernelGetMemBlockBase(*uid, &base);
    return base;
}

static SceGxmContextParams valid(void) {
    SceGxmContextParams params = { 0 };
    params.hostMem = host_mem;
    params.hostMemSize = HOST_SIZE;
    params.vdmRingBufferMem = rings_base;
    params.vdmRingBufferMemSize = VDM_SIZE;
    params.vertexRingBufferMem = rings_base + MIB;
    params.vertexRingBufferMemSize = VERTEX_SIZE;
    params.fragmentRingBufferMem = rings_base + 256 * KIB;
    params.fragmentRingBufferMemSize = FRAGMENT_SIZE;
    params.fragmentUsseRingBufferMem = usse_base;
    params.fragmentUsseRingBufferMemSize = USSE_SIZE;
    params.fragmentUsseRingBufferOffset = usse_offset;
    return params;
}

// Makes a context, prints the result and destroys a context that was made, printing that too
static void create_once(const char *label, const SceGxmContextParams *params) {
    SceGxmContext *context = NULL;
    const int created = sceGxmCreateContext(params, &context);
    PRINTF(created, "%s", label);
    if (created == 0)
        PRINTF(sceGxmDestroyContext(context), "%s: destroy it", label);
}

static void order_cases(void) {
    SceGxmContextParams p = valid();
    p.hostMem = host_mem + 2;
    p.hostMemSize = 0;
    create_once("host memory 2 bytes in with size 0", &p);

    p = valid();
    p.hostMem = NULL;
    p.hostMemSize = 0;
    create_once("host memory NULL with size 0", &p);

    p = valid();
    p.hostMemSize = 2;
    create_once("host memory of size 2", &p);

    p = valid();
    p.hostMemSize = HOST_SIZE + 2;
    create_once("host memory of size 2 KiB plus 2", &p);

    p = valid();
    p.vdmRingBufferMemSize = 2;
    create_once("VDM ring buffer of size 2", &p);

    p = valid();
    p.vdmRingBufferMemSize = 4 * KIB + 2;
    create_once("VDM ring buffer of size 4 KiB plus 2", &p);

    p = valid();
    p.fragmentUsseRingBufferMemSize = 4 * KIB - 2;
    create_once("fragment USSE ring buffer of size 4 KiB less 2", &p);

    p = valid();
    p.fragmentUsseRingBufferMemSize = 4 * KIB + 2;
    create_once("fragment USSE ring buffer of size 4 KiB plus 2", &p);

    p = valid();
    p.hostMemSize = 2;
    p.vdmRingBufferMem = NULL;
    create_once("host memory of size 2 and a NULL VDM ring buffer", &p);

    p = valid();
    p.vdmRingBufferMem = NULL;
    p.fragmentRingBufferMemSize = 0;
    create_once("a NULL VDM ring buffer and fragment ring buffer of size 0", &p);

    p = valid();
    p.vdmRingBufferMemSize = 0;
    p.vertexRingBufferMem = NULL;
    create_once("VDM ring buffer of size 0 and a NULL vertex ring buffer", &p);

    p = valid();
    p.fragmentRingBufferMem = NULL;
    p.fragmentUsseRingBufferMemSize = 0;
    create_once("a NULL fragment ring buffer and fragment USSE ring buffer of size 0", &p);
}

static void offset_cases(void) {
    for (unsigned int top = 0; top <= 10; top++) {
        SceGxmContextParams p = valid();
        p.fragmentUsseRingBufferOffset = (usse_offset & 0x00ffffff) | (top << 24);
        char label[64];
        sceClibSnprintf(label, sizeof(label), "offset top byte %u", top);
        create_once(label, &p);
    }

    SceGxmContextParams p = valid();
    p.fragmentUsseRingBufferOffset = (usse_offset & 0x00ffffff) | (3u << 24);
    p.hostMemSize = 2;
    create_once("offset top byte 3 and host memory of size 2", &p);

    p = valid();
    p.fragmentUsseRingBufferOffset = (usse_offset & 0x00ffffff) | (3u << 24);
    p.vertexRingBufferMem = rings_base + 64 * KIB;
    create_once("offset top byte 3 and an overlap", &p);
}

static void overlap_cases(void) {
    // The fragment ring buffer comes after the vertex ring buffer here, so only the pair under test
    // touches or overlaps
    SceGxmContextParams p = valid();
    p.vertexRingBufferMem = rings_base + VDM_SIZE;
    p.fragmentRingBufferMem = rings_base + 3 * MIB;
    create_once("VDM and vertex ring buffers touching", &p);

    p = valid();
    p.vertexRingBufferMem = rings_base + VDM_SIZE;
    p.fragmentRingBufferMem = rings_base + VDM_SIZE + VERTEX_SIZE;
    create_once("vertex and fragment ring buffers touching", &p);

    p = valid();
    p.fragmentRingBufferMem = rings_base + VDM_SIZE;
    create_once("VDM and fragment ring buffers touching", &p);

    p = valid();
    p.vertexRingBufferMem = rings_base + VDM_SIZE - 4;
    p.fragmentRingBufferMem = rings_base + 3 * MIB;
    create_once("VDM and vertex ring buffers overlapping by 4 bytes", &p);

    p = valid();
    p.fragmentRingBufferMem = rings_base + VDM_SIZE - 4;
    create_once("VDM and fragment ring buffers overlapping by 4 bytes", &p);

    p = valid();
    p.fragmentRingBufferMem = rings_base + MIB + VERTEX_SIZE - 4;
    create_once("vertex and fragment ring buffers overlapping by 4 bytes", &p);

    p = valid();
    p.fragmentUsseRingBufferMem = rings_base;
    create_once("fragment USSE ring buffer in the CPU memory of the VDM ring buffer", &p);

    p = valid();
    p.fragmentRingBufferMem = rings_base + VDM_SIZE - 4;
    PRINT("an overlap with a NULL context pointer", sceGxmCreateContext(&p, NULL));
    p = valid();
    PRINT("the valid parameters with a NULL context pointer", sceGxmCreateContext(&p, NULL));
}

int main(void) {
    SceGxmContextParams empty = { 0 };
    SceGxmContext *context = NULL;
    PRINT("before initializing: all zero parameters", sceGxmCreateContext(&empty, &context));
    PRINT("before initializing: NULL parameters", sceGxmCreateContext(NULL, &context));
    PRINT("before initializing: a NULL context pointer", sceGxmCreateContext(&empty, NULL));

    PRINT("initialize libgxm", initialize());
    SceUID rings_uid, usse_uid;
    rings_base = alloc(&rings_uid, 4 * MIB);
    usse_base = alloc(&usse_uid, 64 * KIB);
    PRINT("the ring buffer block", rings_uid >= 0 && rings_base != NULL);
    PRINT("the USSE block", usse_uid >= 0 && usse_base != NULL);
    if (rings_base == NULL || usse_base == NULL) {
        sceGxmTerminate();
        test_exit();
        return 0;
    }
    PRINT("map the ring buffers", sceGxmMapMemory(rings_base, 4 * MIB, SCE_GXM_MEMORY_ATTRIB_READ));
    PRINT("map the USSE ring buffer", sceGxmMapFragmentUsseMemory(usse_base, 64 * KIB, &usse_offset));

    SceGxmContextParams p = valid();
    create_once("the valid parameters", &p);
    order_cases();
    offset_cases();
    overlap_cases();

    PRINT("unmap the USSE ring buffer", sceGxmUnmapFragmentUsseMemory(usse_base));
    PRINT("unmap the ring buffers", sceGxmUnmapMemory(rings_base));
    sceKernelFreeMemBlock(usse_uid);
    sceKernelFreeMemBlock(rings_uid);
    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
