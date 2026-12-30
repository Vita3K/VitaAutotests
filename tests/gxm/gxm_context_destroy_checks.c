// sceGxmDestroyContext with a deferred context that has memory of its own and recorded a list there. It's refused, and
// the context goes on where it was: the get functions still say so, and the next list has its uniform buffers there and
// calls no callback. The lists are never executed, so the GPU doesn't take part. gxm_context_destroy_after_callback has
// the same for memory of the callbacks, gxm_deferred_context_destroy_checks for sceGxmDestroyDeferredContext, and
// gxm_context_destroy_null has the call with NULL.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    char *places[KIND_COUNT];
    record_in_own_memory(places);
    destroy_as_immediate(places);
    test_exit();
    return 0;
}
