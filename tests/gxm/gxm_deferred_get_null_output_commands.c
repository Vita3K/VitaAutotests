// sceGxmGetDeferredContextVdmBuffer with NULL for the output, for a context that has commands memory. It's refused, and
// the same call with an output still gives the start of this memory.
#include "deferred_context.h"

int main(void) {
    set_up();
    SceGxmDeferredContextParams params = valid_params();
    set_memory(&params, COMMANDS, memory, MEMORY_SIZE);
    SceGxmContext *const context = create_to_use(&params);
    PRINT_REFUSED(sceGxmGetDeferredContextVdmBuffer(context, NULL), "get the commands memory without an output");
    void *place = NULL;
    PRINT("get the commands memory", sceGxmGetDeferredContextVdmBuffer(context, &place));
    PRINT("it starts where the app gave it", place == memory);
    PRINT("destroy the context", sceGxmDestroyDeferredContext(context));

    test_exit();
    return 0;
}
