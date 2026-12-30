// A vertex uniform buffer that is too large for the memory that a draw of a deferred context left, when the callback
// for vertex memory gives 4 bytes less than it was asked for. This memory is the second one that the context got, for a
// buffer that didn't fit into the first one. The reservation fails and leaves its output as it was. The list goes on in
// the second memory: the next small uniform buffers are behind the ones of the draw, without a call of a callback, and
// another draw works. The list is never executed, so the GPU doesn't take part.
// gxm_deferred_callback_too_little_fragment has the first fragment uniforms of a context, and
// gxm_deferred_callback_none_vertex a callback that gives nothing.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    set_up_large_program();
    reserve_vertex_without_memory(TOO_LITTLE);
    test_exit();
    return 0;
}
