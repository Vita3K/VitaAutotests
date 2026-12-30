// sceGxmSetDeferredContextVdmBuffer with a size that isn't a multiple of 4, for a context without memory of its own,
// which got some from its callbacks for a list. It's refused, and the context goes on where it was: the get functions
// still say so, and the next list has its uniform buffers there and calls no callback. More lists behind it use more
// than the refused size, without a call of the callback for this memory. The lists are never executed, so the GPU
// doesn't take part. gxm_deferred_set_unaligned_size_commands_memory has the same for a context with memory of its own.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    char *places[KIND_COUNT];
    record_in_callback_memory(places);
    set_wrong_memory("commands memory with a size that isn't aligned", COMMANDS, own_memory + OTHER_PLACE, KIB + 2,
                     places);
    test_exit();
    return 0;
}
