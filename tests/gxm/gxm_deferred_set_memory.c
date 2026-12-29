// Checks the memory that an app gives a deferred context itself, at its creation or with the set functions, where the
// get functions say that the free memory starts, and what these functions refuse. The lists are never executed, so the
// GPU doesn't take part.
// - "created": a context that is created with memory. The get functions give the start of each memory, and a list with
//   a draw calls no callback and has its uniform buffers there. The next list goes on where the get functions say
// - "set": the same after the set functions gave it other memory
// - "taken away": with NULL and a size of 0 the next list asks the callbacks
// - the errors for memory that isn't aligned or too small, inside of a command list, on the immediate context, and with
//   NULL pointers
// Places are offsets in the memory. How much a list uses isn't printed, only that it's at least what the uniforms need.
#include "deferred_memory.h"

#define KIND_BYTES (16 * KIB)

// vitasdk has stubs for them but no prototypes
int sceGxmSetDeferredContextVdmBuffer(SceGxmContext *context, void *mem, unsigned int size);
int sceGxmSetDeferredContextVertexBuffer(SceGxmContext *context, void *mem, unsigned int size);
int sceGxmSetDeferredContextFragmentBuffer(SceGxmContext *context, void *mem, unsigned int size);
int sceGxmGetDeferredContextVdmBuffer(const SceGxmContext *context, void **mem);
int sceGxmGetDeferredContextVertexBuffer(const SceGxmContext *context, void **mem);
int sceGxmGetDeferredContextFragmentBuffer(const SceGxmContext *context, void **mem);

static int set_memory(SceGxmContext *context, int kind, void *mem, unsigned int size) {
    if (kind == COMMANDS)
        return sceGxmSetDeferredContextVdmBuffer(context, mem, size);
    return kind == VERTEX ? sceGxmSetDeferredContextVertexBuffer(context, mem, size)
                          : sceGxmSetDeferredContextFragmentBuffer(context, mem, size);
}

static int get_memory(const SceGxmContext *context, int kind, void **mem) {
    if (kind == COMMANDS)
        return sceGxmGetDeferredContextVdmBuffer(context, mem);
    return kind == VERTEX ? sceGxmGetDeferredContextVertexBuffer(context, mem)
                          : sceGxmGetDeferredContextFragmentBuffer(context, mem);
}

// Prints where the get functions say that the free memory starts, right after the context got the memory
static void print_start(const char *name, char *const memory[KIND_COUNT]) {
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        void *place = NULL;
        PRINTF(get_memory(deferred, kind, &place), "%s: get the %s memory", name, kind_names[kind]);
        PRINTF((char *)place - memory[kind], "%s: free %s memory starts at", name, kind_names[kind]);
    }
}

// Records a list with one draw, and gives the uniform buffers that it reserved
static int record_list(void *buffers[KIND_COUNT]) {
    int result = sceGxmBeginCommandList(deferred);
    if (result < 0)
        return result;
    sceGxmSetVertexProgram(deferred, small_vertex);
    sceGxmSetFragmentProgram(deferred, fragment);
    result = sceGxmSetVertexStream(deferred, 0, vertices);
    if (result >= 0)
        result = sceGxmReserveVertexDefaultUniformBuffer(deferred, &buffers[VERTEX]);
    if (result >= 0)
        result = sceGxmReserveFragmentDefaultUniformBuffer(deferred, &buffers[FRAGMENT]);
    if (result >= 0)
        result = draw();
    SceGxmCommandList list;
    const int end = sceGxmEndCommandList(deferred, &list);
    return result < 0 ? result : end;
}

// Records two lists, which use the memory from its start on
static void two_lists(const char *name, char *const memory[KIND_COUNT]) {
    start_case(ENOUGH);
    void *buffers[KIND_COUNT] = { NULL }, *next_buffers[KIND_COUNT] = { NULL }, *places[KIND_COUNT] = { NULL };
    PRINTF(record_list(buffers), "%s: first list", name);
    PRINTF((char *)buffers[VERTEX] - memory[VERTEX], "%s: vertex uniforms at", name);
    PRINTF((char *)buffers[FRAGMENT] - memory[FRAGMENT], "%s: fragment uniforms at", name);

    const int needed[KIND_COUNT] = { 4, 64, 16 };
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        PRINTF(get_memory(deferred, kind, &places[kind]), "%s: get the %s memory after it", name, kind_names[kind]);
        const char *const place = places[kind];
        PRINTF(place >= memory[kind] + needed[kind] && place < memory[kind] + KIND_BYTES,
               "%s: the list used %s memory", name, kind_names[kind]);
    }

    PRINTF(record_list(next_buffers), "%s: second list", name);
    for (int kind = VERTEX; kind < KIND_COUNT; kind++) {
        const unsigned int place = ((unsigned int)places[kind] + 3) & ~3u;
        PRINTF((unsigned int)next_buffers[kind] - place, "%s: %s uniforms of the second list behind it", name,
               kind_names[kind]);
    }
    PRINTF(calls[COMMANDS] + calls[VERTEX] + calls[FRAGMENT], "%s: calls of the callbacks", name);
}

static void context_with_memory(void) {
    char *memory[KIND_COUNT], *other_memory[KIND_COUNT];
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        memory[kind] = own_memory + kind * KIND_BYTES;
        other_memory[kind] = own_memory + (KIND_COUNT + kind) * KIND_BYTES;
    }

    SceGxmDeferredContextParams params = context_params();
    params.vdmRingBufferMem = memory[COMMANDS];
    params.vdmRingBufferMemSize = KIND_BYTES;
    params.vertexRingBufferMem = memory[VERTEX];
    params.vertexRingBufferMemSize = KIND_BYTES;
    params.fragmentRingBufferMem = memory[FRAGMENT];
    params.fragmentRingBufferMemSize = KIND_BYTES;
    const int error = sceGxmCreateDeferredContext(&params, &deferred);
    PRINT("create a context with memory", error);
    if (error < 0)
        test_exit();
    print_start("created", memory);
    two_lists("created", memory);

    for (int kind = 0; kind < KIND_COUNT; kind++)
        PRINTF(set_memory(deferred, kind, other_memory[kind], KIND_BYTES), "set the %s memory", kind_names[kind]);
    print_start("set", other_memory);
    two_lists("set", other_memory);

    for (int kind = 0; kind < KIND_COUNT; kind++)
        PRINTF(set_memory(deferred, kind, NULL, 0), "take the %s memory away", kind_names[kind]);
    start_case(ENOUGH);
    void *buffers[KIND_COUNT] = { NULL };
    PRINT("taken away: list", record_list(buffers));
    for (int kind = 0; kind < KIND_COUNT; kind++)
        PRINTF(calls[kind], "taken away: calls of the %s callback", kind_names[kind]);
    PRINT("taken away: vertex uniforms at", (char *)buffers[VERTEX] - given[VERTEX]);
    PRINT("taken away: fragment uniforms at", (char *)buffers[FRAGMENT] - given[FRAGMENT]);
}

static void refused_memory(void) {
    void *place = NULL;
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        const char *const name = kind_names[kind];
        PRINTF(set_memory(deferred, kind, own_memory + 2, KIND_BYTES), "set %s: not aligned", name);
        PRINTF(set_memory(deferred, kind, own_memory, KIB - 4), "set %s: 4 bytes too small", name);
        PRINTF(set_memory(deferred, kind, own_memory, KIB + 2), "set %s: size not aligned", name);
        PRINTF(set_memory(deferred, kind, NULL, KIB), "set %s: NULL with a size", name);
        PRINTF(set_memory(render_context, kind, own_memory, KIND_BYTES), "set %s: immediate context", name);
        PRINTF(get_memory(render_context, kind, &place), "get %s: immediate context", name);
        PRINTF(set_memory(deferred, kind, own_memory + kind * KIB, KIB), "set %s: smallest size", name);
    }

    start_case(ENOUGH);
    PRINT("begin a list", sceGxmBeginCommandList(deferred));
    PRINT("begin a list in a list", sceGxmBeginCommandList(deferred));
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        PRINTF(set_memory(deferred, kind, own_memory, KIND_BYTES), "set %s: in a list", kind_names[kind]);
        PRINTF(get_memory(deferred, kind, &place), "get %s: in a list", kind_names[kind]);
    }
    SceGxmCommandList list;
    PRINT("end the list", sceGxmEndCommandList(deferred, &list));
    PRINT("end the list again", sceGxmEndCommandList(deferred, &list));
    PRINT("calls of the callbacks", calls[COMMANDS] + calls[VERTEX] + calls[FRAGMENT]);
}

// Creates a context and destroys it again
static int create(const SceGxmDeferredContextParams *params) {
    static char host_memory[SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE + 4] __attribute__((aligned(16)));
    SceGxmDeferredContextParams copy = *params;
    if (copy.hostMem != NULL)
        copy.hostMem = host_memory + (copy.hostMem != context_params().hostMem ? 2 : 0);
    SceGxmContext *context = NULL;
    const int error = sceGxmCreateDeferredContext(&copy, &context);
    return error < 0 ? error : sceGxmDestroyDeferredContext(context);
}

static void refused_contexts(void) {
    SceGxmDeferredContextParams params = context_params();
    PRINT("create without memory", create(&params));
    params.hostMem = (char *)params.hostMem + 2;
    PRINT("create: host memory not aligned", create(&params));
    params = context_params();
    params.hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE - 4;
    PRINT("create: host memory 4 bytes too small", create(&params));
    params.hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE + 2;
    PRINT("create: size of the host memory not aligned", create(&params));

    for (int kind = 0; kind < KIND_COUNT; kind++) {
        params = context_params();
        void **const mem = kind == COMMANDS ? &params.vdmRingBufferMem
            : kind == VERTEX                ? &params.vertexRingBufferMem
                                            : &params.fragmentRingBufferMem;
        SceSize *const size = kind == COMMANDS ? &params.vdmRingBufferMemSize
            : kind == VERTEX                   ? &params.vertexRingBufferMemSize
                                               : &params.fragmentRingBufferMemSize;
        *mem = own_memory + 2;
        *size = KIND_BYTES;
        PRINTF(create(&params), "create: %s memory not aligned", kind_names[kind]);
        *mem = own_memory;
        *size = KIB - 4;
        PRINTF(create(&params), "create: %s memory 4 bytes too small", kind_names[kind]);
        *size = KIB + 2;
        PRINTF(create(&params), "create: size of the %s memory not aligned", kind_names[kind]);
        *mem = NULL;
        *size = KIB;
        PRINTF(create(&params), "create: NULL for the %s memory with a size", kind_names[kind]);
    }
}

static void null_pointers(void) {
    void *place = NULL;
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        PRINTF(set_memory(NULL, kind, own_memory, KIND_BYTES), "set %s: NULL context", kind_names[kind]);
        PRINTF(get_memory(NULL, kind, &place), "get %s: NULL context", kind_names[kind]);
        PRINTF(get_memory(deferred, kind, NULL), "get %s: NULL for the memory", kind_names[kind]);
    }
    SceGxmCommandList list;
    PRINT("begin with a NULL context", sceGxmBeginCommandList(NULL));
    PRINT("end with a NULL context", sceGxmEndCommandList(NULL, &list));
    start_case(ENOUGH);
    PRINT("begin the last list", sceGxmBeginCommandList(deferred));
    PRINT("end with a NULL list", sceGxmEndCommandList(deferred, NULL));
    PRINT("end the last list", sceGxmEndCommandList(deferred, &list));

    SceGxmDeferredContextParams params = context_params();
    params.hostMem = NULL;
    PRINT("create: NULL for the host memory", create(&params));
    params = context_params();
    params.vdmCallback = NULL;
    PRINT("create: NULL for the commands callback", create(&params));
    params = context_params();
    params.vertexCallback = NULL;
    PRINT("create: NULL for the vertex callback", create(&params));
    params = context_params();
    params.fragmentCallback = NULL;
    PRINT("create: NULL for the fragment callback", create(&params));
    SceGxmContext *context = NULL;
    PRINT("create: NULL parameters", sceGxmCreateDeferredContext(NULL, &context));
    params = context_params();
    PRINT("create: NULL for the context", sceGxmCreateDeferredContext(&params, NULL));
}

int main(void) {
    set_up_memory_and_programs();
    context_with_memory();
    refused_memory();
    refused_contexts();
    null_pointers();
    PRINT("destroy the context", sceGxmDestroyDeferredContext(deferred));
    test_exit();
    return 0;
}
