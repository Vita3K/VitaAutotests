// Checks which memory a deferred context asks its callbacks for when an app reserves default uniform buffers, and what
// happens when a callback gives no memory or too little. The context starts without memory and its lists are never
// executed, so the GPU doesn't take part.
// - "begin": the start of a command list, which needs memory for commands only
// - "vertex" and "fragment": a small default uniform buffer, 64 bytes for the vertex program and 16 for the fragment
//   program
// - "vertex again": the same without a draw in between, and "after a draw" with one
// - "large": a program with 8 KiB of default uniforms, which don't fit into the memory of the calls before
// - "too little" and "none": the callback gives 4 bytes less than it was asked for, or NULL
// - "small after none": the small program again, which still fits into the memory from before
// - "not aligned": the callback gives an address that isn't aligned to 4 bytes
// - "draws without memory": draws until one fails because the callbacks give no memory any more
// - "begin without memory" and "begin with too little": the start of a list when the callback gives none or too little
// - the errors without a program, outside of a command list or a scene, and with NULL pointers
// For each reservation it prints the result, how often its callback and the other two were called, the size that was
// asked for and where the buffer is in the memory of the callback.
#include "deferred_memory.h"

#define MAX_DRAWS 10000

// vitasdk has a stub for it but no prototype
int sceGxmSetDeferredContextVdmBuffer(SceGxmContext *context, void *mem, unsigned int size);

static int all_calls(void) {
    return calls[COMMANDS] + calls[VERTEX] + calls[FRAGMENT];
}

static void print_calls(const char *name, int kind) {
    PRINTF(calls[kind], "%s: calls of the %s callback", name, kind_names[kind]);
    if (calls[kind] > 0) {
        PRINTF(requests[kind], "%s: bytes it was asked for", name);
        PRINTF(sizes_before[kind], "%s: size before the callback sets it", name);
    }
    PRINTF(all_calls() - calls[kind], "%s: calls of the other callbacks", name);
}

// Reserves the buffer of the vertex or the fragment program and prints the result and the calls
static char *reserve(const char *name, int kind) {
    void *buffer = NULL;
    const int error = kind == VERTEX ? sceGxmReserveVertexDefaultUniformBuffer(deferred, &buffer)
                                     : sceGxmReserveFragmentDefaultUniformBuffer(deferred, &buffer);
    PRINTF(error, "%s: result", name);
    print_calls(name, kind);
    if (error >= 0)
        PRINTF((char *)buffer - given[kind], "%s: place in the memory", name);
    return error < 0 ? NULL : buffer;
}

static void reservations(void) {
    start_case(ENOUGH);
    PRINT("begin: result", sceGxmBeginCommandList(deferred));
    print_calls("begin", COMMANDS);

    sceGxmSetVertexProgram(deferred, small_vertex);
    sceGxmSetFragmentProgram(deferred, fragment);
    PRINT("set the vertex stream", sceGxmSetVertexStream(deferred, 0, vertices));

    start_case(ENOUGH);
    const char *const first = reserve("vertex", VERTEX);
    start_case(ENOUGH);
    PRINT("vertex again: the same buffer", reserve("vertex again", VERTEX) == first);
    start_case(ENOUGH);
    reserve("fragment", FRAGMENT);
    PRINT("draw", draw());

    start_case(ENOUGH);
    void *buffer = NULL;
    PRINT("vertex after a draw: result", sceGxmReserveVertexDefaultUniformBuffer(deferred, &buffer));
    print_calls("vertex after a draw", VERTEX);
    // Behind the first buffer, in the memory that the callback gave for it
    PRINT("vertex after a draw: behind the first buffer",
          first != NULL && (char *)buffer >= first + 64 && (char *)buffer + 64 <= given[VERTEX] + requests[VERTEX]);

    sceGxmSetVertexProgram(deferred, large_vertex);
    start_case(ENOUGH);
    reserve("large", VERTEX);

    sceGxmSetVertexProgram(deferred, small_vertex);
    start_case(ENOUGH);
    reserve("small after large", VERTEX);
    PRINT("small after large: draw", draw());

    // The memory has no room for the large program any more
    sceGxmSetVertexProgram(deferred, large_vertex);
    start_case(TOO_LITTLE);
    char *const kept = given[VERTEX];
    reserve("too little", VERTEX);
    start_case(NONE);
    reserve("none", VERTEX);

    // The memory of the last call that worked still has room for the small program
    sceGxmSetVertexProgram(deferred, small_vertex);
    start_case(NONE);
    given[VERTEX] = kept;
    buffer = NULL;
    PRINT("small after none: result", sceGxmReserveVertexDefaultUniformBuffer(deferred, &buffer));
    print_calls("small after none", VERTEX);
    PRINT("small after none: in the memory from before",
          (char *)buffer >= kept && (char *)buffer < kept + LARGE_WORDS * 4 + 4);

    sceGxmSetVertexProgram(deferred, large_vertex);
    start_case(NOT_ALIGNED);
    reserve("not aligned", VERTEX);
}

static void draws_without_memory(void) {
    sceGxmSetVertexProgram(deferred, small_vertex);
    start_case(NONE);
    int error = 0, draws = 0;
    while (error >= 0 && draws < MAX_DRAWS) {
        void *buffer;
        error = sceGxmReserveVertexDefaultUniformBuffer(deferred, &buffer);
        if (error >= 0)
            error = sceGxmReserveFragmentDefaultUniformBuffer(deferred, &buffer);
        if (error >= 0)
            error = draw();
        draws++;
    }
    PRINT("draws without memory: first error", error);
    PRINT("draws without memory: some draws worked", draws > 1);
    PRINT("draws without memory: a callback was called", all_calls() > 0);

    // The context goes on when there is memory again
    start_case(ENOUGH);
    void *buffer;
    PRINT("draws with memory again: vertex buffer", sceGxmReserveVertexDefaultUniformBuffer(deferred, &buffer));
    PRINT("draws with memory again: fragment buffer", sceGxmReserveFragmentDefaultUniformBuffer(deferred, &buffer));
    PRINT("draws with memory again: draw", draw());

    SceGxmCommandList list;
    PRINT("end the command list", sceGxmEndCommandList(deferred, &list));
}

static void begin_without_memory(void) {
    // Takes the memory for commands away, which a list that began before could still use
    PRINT("take the memory for commands away", sceGxmSetDeferredContextVdmBuffer(deferred, NULL, 0));
    start_case(NONE);
    PRINT("begin without memory: result", sceGxmBeginCommandList(deferred));
    print_calls("begin without memory", COMMANDS);
    start_case(TOO_LITTLE);
    PRINT("begin with too little: result", sceGxmBeginCommandList(deferred));
    print_calls("begin with too little", COMMANDS);
    start_case(ENOUGH);
    PRINT("begin with memory again: result", sceGxmBeginCommandList(deferred));
    SceGxmCommandList list;
    PRINT("begin with memory again: end", sceGxmEndCommandList(deferred, &list));
}

static void errors(void) {
    void *buffer = NULL;
    PRINT("vertex outside of a command list", sceGxmReserveVertexDefaultUniformBuffer(deferred, &buffer));
    PRINT("fragment outside of a command list", sceGxmReserveFragmentDefaultUniformBuffer(deferred, &buffer));
    PRINT("vertex outside of a scene", sceGxmReserveVertexDefaultUniformBuffer(render_context, &buffer));
    PRINT("fragment outside of a scene", sceGxmReserveFragmentDefaultUniformBuffer(render_context, &buffer));

    // A new context has no programs yet
    PRINT("destroy the deferred context", sceGxmDestroyDeferredContext(deferred));
    const SceGxmDeferredContextParams params = context_params();
    PRINT("create it again", sceGxmCreateDeferredContext(&params, &deferred));
    start_case(ENOUGH);
    PRINT("begin a list without programs", sceGxmBeginCommandList(deferred));
    start_case(ENOUGH);
    PRINT("vertex without a program", sceGxmReserveVertexDefaultUniformBuffer(deferred, &buffer));
    PRINT("fragment without a program", sceGxmReserveFragmentDefaultUniformBuffer(deferred, &buffer));
    PRINT("without a program: calls of the callbacks", all_calls());

    PRINT("vertex with NULL for the buffer", sceGxmReserveVertexDefaultUniformBuffer(deferred, NULL));
    PRINT("fragment with NULL for the buffer", sceGxmReserveFragmentDefaultUniformBuffer(deferred, NULL));
    PRINT("vertex with NULL for the context", sceGxmReserveVertexDefaultUniformBuffer(NULL, &buffer));
    PRINT("fragment with NULL for the context", sceGxmReserveFragmentDefaultUniformBuffer(NULL, &buffer));
    SceGxmCommandList list;
    PRINT("end the list without programs", sceGxmEndCommandList(deferred, &list));
}

int main(void) {
    set_up_memory_and_programs();
    const SceGxmDeferredContextParams params = context_params();
    const int error = sceGxmCreateDeferredContext(&params, &deferred);
    PRINT("create the deferred context", error);
    if (error < 0)
        test_exit();
    reservations();
    draws_without_memory();
    begin_without_memory();
    errors();
    PRINT("destroy the context", sceGxmDestroyDeferredContext(deferred));
    test_exit();
    return 0;
}
