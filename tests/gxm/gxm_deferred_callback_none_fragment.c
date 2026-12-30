// The first fragment uniform buffer of a deferred context, when the callback for fragment memory gives NULL. The
// reservation fails and leaves its output as it was. The list goes on: the same reservation works when the callback
// gives memory, and so does a draw. The next uniform buffers are behind the ones of this draw, without a call of a
// callback, and another draw works. The list is never executed, so the GPU doesn't take part.
// gxm_deferred_callback_none_vertex has vertex uniforms that are too large for the memory of the context, and
// gxm_deferred_callback_too_little_fragment a callback that gives too little.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    reserve_fragment_without_memory(NONE);
    test_exit();
    return 0;
}
