// sceGxmDestroyContext with a deferred context without memory of its own, which got some from its callbacks for a list.
// It's refused, and the context goes on where it was: the get functions still say so, and the next list has its uniform
// buffers there and calls no callback. The lists are never executed, so the GPU doesn't take part.
// gxm_context_destroy_checks has the same for a context with memory of its own.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    char *places[KIND_COUNT];
    record_in_callback_memory(places);
    destroy_as_immediate(places);
    test_exit();
    return 0;
}
