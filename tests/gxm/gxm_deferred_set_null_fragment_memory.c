// sceGxmSetDeferredContextFragmentBuffer with NULL and a size, for a context that has memory of its own and recorded a
// list there. It's refused, and the context goes on where it was: the get functions still say so, and the next list has
// its uniform buffers there and calls no callback. More lists behind it use more than the refused size, without a call
// of the callback for this memory. The lists are never executed, so the GPU doesn't take part.
// gxm_deferred_set_null_fragment_after_callback has the same for memory of the callbacks, and the tests whose names
// start with gxm_deferred_set_unaligned_ and gxm_deferred_set_small_ have other wrong memory.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    char *places[KIND_COUNT];
    record_in_own_memory(places);
    set_wrong_memory("NULL fragment memory", FRAGMENT, NULL, KIB, places);
    test_exit();
    return 0;
}
