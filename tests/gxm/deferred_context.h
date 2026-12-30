// Right and wrong parameters for deferred contexts, and an immediate context that needs no shaders, for the tests of
// what sceGxmCreateDeferredContext and other functions for contexts refuse. They draw nothing, so nothing should ask
// the callbacks for memory for a draw, and the GPU isn't used.
#pragma once

#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "deferred_prototypes.h"
#include "test.h"

#define KIB 1024u
#define HOST_SIZE SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE
// The smallest memory for commands, vertices or fragments
#define SMALLEST KIB
#define MEMORY_SIZE (8 * KIB)

enum { COMMANDS, VERTEX, FRAGMENT, KIND_COUNT };

// What can be wrong. First come three each for the host memory and the memory for commands, vertices and fragments,
// then the overlaps, and at the end the ones with NULL: the callbacks and these three memories
enum {
    NOT_ALIGNED,
    TOO_SMALL,
    NO_MULTIPLE,
    FAULTS_OF_MEMORY,
    OVERLAPS = 4 * FAULTS_OF_MEMORY,
    NULL_CALLBACKS = OVERLAPS + 3,
    NULL_MEMORIES = NULL_CALLBACKS + KIND_COUNT,
    FAULTS = NULL_MEMORIES + KIND_COUNT
};

#define FAULT(fault) (1u << (fault))

static const char *const fault_names[FAULTS] = {
    "host memory not aligned",
    "host memory too small",
    "host memory size no multiple of 4",
    "commands memory not aligned",
    "commands memory too small",
    "commands memory size no multiple of 4",
    "vertex memory not aligned",
    "vertex memory too small",
    "vertex memory size no multiple of 4",
    "fragment memory not aligned",
    "fragment memory too small",
    "fragment memory size no multiple of 4",
    "commands and vertex memory overlapping",
    "commands and fragment memory overlapping",
    "vertex and fragment memory overlapping",
    "no commands callback",
    "no vertex callback",
    "no fragment callback",
    "NULL commands memory",
    "NULL vertex memory",
    "NULL fragment memory",
};

// The two memories of each overlap
static const int overlaps[3][2] = { { COMMANDS, VERTEX }, { COMMANDS, FRAGMENT }, { VERTEX, FRAGMENT } };

static char host_memory[HOST_SIZE + 64] __attribute__((aligned(16)));

// The memory for commands, vertices and fragments
static char *memory;

static void display_callback(const void *data) {
    (void)data;
}

// Initializes libgxm. The test ends when that fails
static inline void start_libgxm(void) {
    const SceGxmInitializeParams params = {
        .displayQueueMaxPendingCount = 2,
        .displayQueueCallback = display_callback,
        .displayQueueCallbackDataSize = 4,
        .parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE,
    };
    PRINT_NEEDED(sceGxmInitialize(&params), "initialize libgxm");
}

static inline void stop_libgxm(void) {
    PRINT_NEEDED(sceGxmTerminate(), "terminate libgxm");
}

// Allocates a memory block and gives its base. The result is -1 when it's 0 and there is no base
static inline int alloc_memory(SceSize size, void **base) {
    *base = NULL;
    const SceUID block
        = sceKernelAllocMemBlock("context memory", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size, NULL);
    const int error = block < 0 ? block : sceKernelGetMemBlockBase(block, base);
    return error == 0 && *base == NULL ? -1 : error;
}

static inline int map_memory(void) {
    void *base;
    const int error = alloc_memory(MEMORY_SIZE, &base);
    memory = base;
    return error != 0 ? error : sceGxmMapMemory(memory, MEMORY_SIZE, SCE_GXM_MEMORY_ATTRIB_RW);
}

// Initializes libgxm and maps the memory. The test ends when that fails
static inline void set_up(void) {
    start_libgxm();
    PRINT_NEEDED(map_memory(), "map the memory");
}

// Nothing here needs memory from a callback, so a call shows in the output
static void *give_nothing(void *args, SceSize requested, SceSize *size) {
    (void)args;
    PRINT("a callback is asked for bytes", requested);
    *size = 0;
    return NULL;
}

// 2 KiB of host memory, three callbacks and no memory
static inline SceGxmDeferredContextParams valid_params(void) {
    const SceGxmDeferredContextParams params = {
        .hostMem = host_memory,
        .hostMemSize = HOST_SIZE,
        .vdmCallback = give_nothing,
        .vertexCallback = give_nothing,
        .fragmentCallback = give_nothing,
    };
    return params;
}

static inline void set_memory(SceGxmDeferredContextParams *params, int kind, char *mem, SceSize size) {
    if (kind == COMMANDS) {
        params->vdmRingBufferMem = mem;
        params->vdmRingBufferMemSize = size;
    } else if (kind == VERTEX) {
        params->vertexRingBufferMem = mem;
        params->vertexRingBufferMemSize = size;
    } else {
        params->fragmentRingBufferMem = mem;
        params->fragmentRingBufferMemSize = size;
    }
}

static inline char *wrong_address(char *address, unsigned int faults, int first) {
    return faults & FAULT(first + NOT_ALIGNED) ? address + 2 : address;
}

static inline SceSize wrong_size(SceSize size, unsigned int faults, int first) {
    if (faults & FAULT(first + TOO_SMALL))
        size -= 4;
    if (faults & FAULT(first + NO_MULTIPLE))
        size += 2;
    return size;
}

// The parameters with the faults of a mask. Without any they are valid, with all three memories
static inline SceGxmDeferredContextParams wrong_params(unsigned int faults) {
    SceGxmDeferredContextParams params = valid_params();
    params.hostMem = wrong_address(host_memory, faults, 0);
    params.hostMemSize = wrong_size(HOST_SIZE, faults, 0);

    char *memories[KIND_COUNT] = { memory, memory + 2 * SMALLEST, memory + 4 * SMALLEST };
    for (int i = 0; i < 3; i++) {
        // By 8 bytes, so they also overlap when one of them is too small or not aligned
        if (faults & FAULT(OVERLAPS + i))
            memories[overlaps[i][1]] = memories[overlaps[i][0]] + SMALLEST - 8;
    }
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        const int first = (kind + 1) * FAULTS_OF_MEMORY;
        char *const mem = faults & FAULT(NULL_MEMORIES + kind) ? NULL : wrong_address(memories[kind], faults, first);
        set_memory(&params, kind, mem, wrong_size(SMALLEST, faults, first));
    }

    if (faults & FAULT(NULL_CALLBACKS + COMMANDS))
        params.vdmCallback = NULL;
    if (faults & FAULT(NULL_CALLBACKS + VERTEX))
        params.vertexCallback = NULL;
    if (faults & FAULT(NULL_CALLBACKS + FRAGMENT))
        params.fragmentCallback = NULL;
    return params;
}

// What sceGxmCreateDeferredContext returns. The test ends when there may be a context that the test doesn't know,
// because the next one uses the same memory: when the result is no error and the output isn't a context, and when a
// creation that is refused gives something else than NULL. One that is refused has to leave the output as it was, so
// NULL is printed too
static inline int create_deferred_context(const char *name, const SceGxmDeferredContextParams *params,
                                          SceGxmContext **context) {
    // Behind the host memory of all cases, so no context starts there
    SceGxmContext *const before = (SceGxmContext *)(host_memory + HOST_SIZE + 48);
    *context = before;
    const int result = sceGxmCreateDeferredContext(params, context);
    if (result >= 0 && (*context == NULL || *context == before)) {
        PRINTF(result, "%s: there is no context, but the result is", name);
        test_exit();
    }
    if (result != 0 && *context != before) {
        PRINTF(result, "%s: the output changed, but the result is", name);
        if (*context != NULL)
            test_exit();
    }
    return result;
}

// The smallest ring buffers of an immediate context
#define COMMANDS_RING 0x1000
#define VERTEX_RING 0x8000
#define FRAGMENT_RING 0x8000
#define USSE_RING 0x1000
#define RINGS (COMMANDS_RING + VERTEX_RING + FRAGMENT_RING)

// Creates an immediate context. It needs no shaders
static inline int create_immediate_context(SceGxmContext **context) {
    void *rings = NULL, *usse_ring = NULL;
    unsigned int usse_offset = 0;
    int error = alloc_memory(RINGS, &rings);
    if (error == 0)
        error = alloc_memory(USSE_RING, &usse_ring);
    if (error == 0)
        error = sceGxmMapMemory(rings, RINGS, SCE_GXM_MEMORY_ATTRIB_RW);
    if (error == 0)
        error = sceGxmMapFragmentUsseMemory(usse_ring, USSE_RING, &usse_offset);
    if (error != 0)
        return error;
    const SceGxmContextParams params = {
        .hostMem = host_memory,
        .hostMemSize = HOST_SIZE,
        .vdmRingBufferMem = rings,
        .vdmRingBufferMemSize = COMMANDS_RING,
        .vertexRingBufferMem = (char *)rings + COMMANDS_RING,
        .vertexRingBufferMemSize = VERTEX_RING,
        .fragmentRingBufferMem = (char *)rings + COMMANDS_RING + VERTEX_RING,
        .fragmentRingBufferMemSize = FRAGMENT_RING,
        .fragmentUsseRingBufferMem = usse_ring,
        .fragmentUsseRingBufferMemSize = USSE_RING,
        .fragmentUsseRingBufferOffset = usse_offset,
    };
    return sceGxmCreateContext(&params, context);
}

// The same for the rest of a test, which ends when that fails
static inline SceGxmContext *create_immediate_to_use(void) {
    SceGxmContext *context = NULL;
    const int error = create_immediate_context(&context);
    PRINT_NEEDED(error == 0 && context == NULL ? -1 : error, "create an immediate context");
    return context;
}

// Creates a context that stays. The test ends when that fails
static inline SceGxmContext *create_to_use(const SceGxmDeferredContextParams *params) {
    SceGxmContext *context;
    const int error = create_deferred_context("create a context", params, &context);
    PRINT("create a context", error);
    if (error != 0)
        test_exit();
    return context;
}

// Creates a context and destroys it again. The test ends when that fails, because the next one uses the same memory
static inline void create(const char *name, const SceGxmDeferredContextParams *params) {
    SceGxmContext *context;
    const int result = create_deferred_context(name, params, &context);
    PRINTF(result, "%s", name);
    if (result != 0)
        return;
    const int destroyed = sceGxmDestroyDeferredContext(context);
    PRINTF(destroyed, "%s: destroy it", name);
    if (destroyed != 0)
        test_exit();
}

// NULL can't be unaligned or overlap
static inline int can_combine_with_null(int missing, int fault) {
    if (missing < NULL_MEMORIES)
        return 1;
    const int kind = missing - NULL_MEMORIES;
    if (fault >= OVERLAPS && fault < NULL_CALLBACKS)
        return overlaps[fault - OVERLAPS][0] != kind && overlaps[fault - OVERLAPS][1] != kind;
    return fault != (kind + 1) * FAULTS_OF_MEMORY + NOT_ALIGNED;
}

// Creates contexts with NULL for this parameter, together with each fault before the callbacks, or for a memory before
// the memories. When both give different errors on their own, this shows the one that is checked first
static inline void create_with_null(int missing) {
    const int end = missing < NULL_MEMORIES ? NULL_CALLBACKS : NULL_MEMORIES;
    for (int fault = 0; fault < end; fault++) {
        if (!can_combine_with_null(missing, fault))
            continue;
        const SceGxmDeferredContextParams params = wrong_params(FAULT(missing) | FAULT(fault));
        char name[96];
        sceClibSnprintf(name, sizeof(name), "%s, %s", fault_names[missing], fault_names[fault]);
        create(name, &params);
    }
}
