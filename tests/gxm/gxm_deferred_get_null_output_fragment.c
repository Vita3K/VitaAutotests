// sceGxmGetDeferredContextFragmentBuffer with NULL for the output, for a context that has fragment memory. It's
// refused, and the same call with an output still gives the start of this memory.
#include "deferred_context.h"

int main(void) {
    set_up();
    SceGxmDeferredContextParams params = valid_params();
    set_memory(&params, FRAGMENT, memory, MEMORY_SIZE);
    SceGxmContext *const context = create_to_use(&params);
    PRINT_REFUSED(sceGxmGetDeferredContextFragmentBuffer(context, NULL), "get the fragment memory without an output");
    void *place = NULL;
    PRINT("get the fragment memory", sceGxmGetDeferredContextFragmentBuffer(context, &place));
    PRINT("it starts where the app gave it", place == memory);
    PRINT("destroy the context", sceGxmDestroyDeferredContext(context));

    test_exit();
    return 0;
}
