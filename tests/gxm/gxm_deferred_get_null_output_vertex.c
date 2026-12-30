// sceGxmGetDeferredContextVertexBuffer with NULL for the output, for a context that has vertex memory. It's refused,
// and the same call with an output still gives the start of this memory.
#include "deferred_context.h"

int main(void) {
    set_up();
    SceGxmDeferredContextParams params = valid_params();
    set_memory(&params, VERTEX, memory, MEMORY_SIZE);
    SceGxmContext *const context = create_to_use(&params);
    PRINT_REFUSED(sceGxmGetDeferredContextVertexBuffer(context, NULL), "get the vertex memory without an output");
    void *place = NULL;
    PRINT("get the vertex memory", sceGxmGetDeferredContextVertexBuffer(context, &place));
    PRINT("it starts where the app gave it", place == memory);
    PRINT("destroy the context", sceGxmDestroyDeferredContext(context));

    test_exit();
    return 0;
}
