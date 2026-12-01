// The pair rule and the overlap rule of sceGxmShaderPatcherCreate for its three memories: the
// buffer, the vertex USSE code and the fragment USSE code. Each memory is a pair of allocation
// callbacks or a static region. The base case has callbacks for all three, which return NULL and
// are never called, and every other case changes one memory of it. A region is in a 192 KiB
// USER_RW_UNCACHE block that isn't mapped. Each patcher that is made is destroyed. The cases, for
// each of the three memories:
// - both callbacks, which works
// - both callbacks and a region
// - the allocation callback alone and the free callback alone
// - a region with no callbacks
// - a base with a size of 0, a size with a NULL base, neither and no callbacks, both callbacks with
//   a size only and both callbacks with a base only
// Then regions that touch or overlap:
// - the buffer region and the vertex USSE region at the same place
// - the vertex and fragment USSE regions at the same place, with the same start and a smaller
//   size, with starts 8 KiB apart that overlap, and touching
// - the buffer region and the fragment USSE region overlapping, and disjoint from the vertex region
//
// On a PS Vita TV on firmware 3.65 a memory works with both callbacks and no region, or with no
// callbacks and a base and a size. Anything else fails with 0x805B0003 (INVALID_VALUE), in all three
// memories. The vertex and fragment USSE regions work at the same place, with the same start and
// size. Any other overlap of two of the three regions fails with INVALID_VALUE.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <stdlib.h>

#include "test.h"

#define KIB 0x400

enum { BUFFER, VERTEX, FRAGMENT, PAIRS };

static const char *const pair_names[PAIRS] = { "buffer", "vertex USSE", "fragment USSE" };

// What one memory of the patcher parameters gets
enum { CALLBACKS, CALLBACKS_REGION, ALLOC_ONLY, FREE_ONLY, REGION, SIZE_ZERO, BASE_NULL, NOTHING,
       CALLBACKS_SIZE, CALLBACKS_BASE, KINDS };

static const char *const kind_names[KINDS] = {
    "both callbacks",
    "both callbacks and a region",
    "the allocation callback alone",
    "the free callback alone",
    "a region with no callbacks",
    "no callbacks and a region of size 0",
    "no callbacks and a size with a NULL base",
    "no callbacks and no region",
    "both callbacks and a size only",
    "both callbacks and a base only",
};

static char *region_base;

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

static void *host_alloc(void *user_data, SceSize size) {
    (void)user_data;
    return malloc(size);
}

static void host_free(void *user_data, void *mem) {
    (void)user_data;
    free(mem);
}

static void *buffer_alloc(void *user_data, SceSize size) {
    (void)user_data;
    (void)size;
    return NULL;
}

static void *usse_alloc(void *user_data, SceSize size, unsigned int *usse_offset) {
    (void)user_data;
    (void)size;
    *usse_offset = 0;
    return NULL;
}

static void mem_free(void *user_data, void *mem) {
    (void)user_data;
    (void)mem;
}

static SceGxmShaderPatcherParams with_callbacks(void) {
    SceGxmShaderPatcherParams params = { 0 };
    params.hostAllocCallback = host_alloc;
    params.hostFreeCallback = host_free;
    params.bufferAllocCallback = buffer_alloc;
    params.bufferFreeCallback = mem_free;
    params.vertexUsseAllocCallback = usse_alloc;
    params.vertexUsseFreeCallback = mem_free;
    params.fragmentUsseAllocCallback = usse_alloc;
    params.fragmentUsseFreeCallback = mem_free;
    return params;
}

// Puts a static region in place of the callbacks of one memory
static void set_region(SceGxmShaderPatcherParams *params, int pair, void *base, SceSize size) {
    if (pair == BUFFER) {
        params->bufferAllocCallback = NULL;
        params->bufferFreeCallback = NULL;
        params->bufferMem = base;
        params->bufferMemSize = size;
    } else if (pair == VERTEX) {
        params->vertexUsseAllocCallback = NULL;
        params->vertexUsseFreeCallback = NULL;
        params->vertexUsseMem = base;
        params->vertexUsseMemSize = size;
    } else {
        params->fragmentUsseAllocCallback = NULL;
        params->fragmentUsseFreeCallback = NULL;
        params->fragmentUsseMem = base;
        params->fragmentUsseMemSize = size;
    }
}

// Changes one memory of params from callbacks to the kind
static void set_kind(SceGxmShaderPatcherParams *params, int pair, int kind) {
    char *const base = region_base;
    const SceSize size = 64 * KIB;
    switch (kind) {
    case CALLBACKS:
        break;
    case CALLBACKS_REGION:
        if (pair == BUFFER) {
            params->bufferMem = base;
            params->bufferMemSize = size;
        } else if (pair == VERTEX) {
            params->vertexUsseMem = base;
            params->vertexUsseMemSize = size;
        } else {
            params->fragmentUsseMem = base;
            params->fragmentUsseMemSize = size;
        }
        break;
    case ALLOC_ONLY:
        if (pair == BUFFER)
            params->bufferFreeCallback = NULL;
        else if (pair == VERTEX)
            params->vertexUsseFreeCallback = NULL;
        else
            params->fragmentUsseFreeCallback = NULL;
        break;
    case FREE_ONLY:
        if (pair == BUFFER)
            params->bufferAllocCallback = NULL;
        else if (pair == VERTEX)
            params->vertexUsseAllocCallback = NULL;
        else
            params->fragmentUsseAllocCallback = NULL;
        break;
    case REGION:
        set_region(params, pair, base, size);
        break;
    case SIZE_ZERO:
        set_region(params, pair, base, 0);
        break;
    case BASE_NULL:
        set_region(params, pair, NULL, size);
        break;
    case NOTHING:
        set_region(params, pair, NULL, 0);
        break;
    case CALLBACKS_SIZE:
        set_region(params, pair, NULL, size);
        if (pair == BUFFER) {
            params->bufferAllocCallback = buffer_alloc;
            params->bufferFreeCallback = mem_free;
        } else if (pair == VERTEX) {
            params->vertexUsseAllocCallback = usse_alloc;
            params->vertexUsseFreeCallback = mem_free;
        } else {
            params->fragmentUsseAllocCallback = usse_alloc;
            params->fragmentUsseFreeCallback = mem_free;
        }
        break;
    default:
        set_region(params, pair, base, 0);
        if (pair == BUFFER) {
            params->bufferAllocCallback = buffer_alloc;
            params->bufferFreeCallback = mem_free;
        } else if (pair == VERTEX) {
            params->vertexUsseAllocCallback = usse_alloc;
            params->vertexUsseFreeCallback = mem_free;
        } else {
            params->fragmentUsseAllocCallback = usse_alloc;
            params->fragmentUsseFreeCallback = mem_free;
        }
        break;
    }
}

// Makes a patcher, prints the result and destroys one that was made, printing that too
static void create_once(const char *what, const SceGxmShaderPatcherParams *params) {
    SceGxmShaderPatcher *patcher = NULL;
    const int created = sceGxmShaderPatcherCreate(params, &patcher);
    PRINTF(created, "%s", what);
    if (created == 0)
        PRINTF(sceGxmShaderPatcherDestroy(patcher), "%s: destroy it", what);
}

static void kind_cases(void) {
    for (int pair = 0; pair < PAIRS; pair++) {
        for (int kind = 0; kind < KINDS; kind++) {
            SceGxmShaderPatcherParams params = with_callbacks();
            set_kind(&params, pair, kind);
            char label[128];
            sceClibSnprintf(label, sizeof(label), "%s: %s", pair_names[pair], kind_names[kind]);
            create_once(label, &params);
        }
    }
}

// Makes a patcher with static regions for the buffer, the vertex USSE code and the fragment USSE
// code, each as start and size in KiB into the block. A size of 0 keeps the callbacks.
static void regions(const char *what, int b_start, int b_size, int v_start, int v_size, int f_start,
                    int f_size) {
    SceGxmShaderPatcherParams params = with_callbacks();
    if (b_size)
        set_region(&params, BUFFER, region_base + b_start * KIB, b_size * KIB);
    if (v_size)
        set_region(&params, VERTEX, region_base + v_start * KIB, v_size * KIB);
    if (f_size)
        set_region(&params, FRAGMENT, region_base + f_start * KIB, f_size * KIB);
    create_once(what, &params);
}

int main(void) {
    PRINT("initialize libgxm", initialize());
    SceUID uid = sceKernelAllocMemBlock("gxm patcher pairs", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                        192 * KIB, NULL);
    void *base = NULL;
    if (uid >= 0)
        sceKernelGetMemBlockBase(uid, &base);
    region_base = base;
    PRINT("the block for the regions", uid >= 0 && region_base != NULL);
    if (region_base == NULL) {
        sceGxmTerminate();
        test_exit();
        return 0;
    }

    kind_cases();
    regions("buffer and vertex regions at the same place", 0, 16, 0, 16, 0, 0);
    regions("vertex and fragment regions at the same place", 0, 0, 0, 16, 0, 16);
    regions("vertex and fragment regions with the same start and a smaller size", 0, 0, 0, 16, 0, 8);
    regions("vertex and fragment regions overlapping", 0, 0, 0, 16, 8, 16);
    regions("vertex and fragment regions touching", 0, 0, 0, 16, 16, 16);
    regions("buffer and fragment regions overlapping", 0, 16, 0, 0, 8, 16);
    regions("buffer, vertex and fragment regions apart", 0, 16, 32, 16, 64, 16);

    sceKernelFreeMemBlock(uid);
    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
