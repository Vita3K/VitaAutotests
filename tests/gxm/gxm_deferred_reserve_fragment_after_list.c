// sceGxmReserveFragmentDefaultUniformBuffer after a list of a deferred context has ended, and before the next one
// starts. The context has memory of its own and still has both programs. The call is refused, and the output stays as
// it was. The context goes on where it was: the get functions still say so, and the next list has its uniform buffers
// there and calls no callback. The lists are never executed, so the GPU doesn't take part.
// gxm_deferred_reserve_fragment_no_list has the same before the first list, for a context without memory.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    reserve_after_list(FRAGMENT);
    test_exit();
    return 0;
}
