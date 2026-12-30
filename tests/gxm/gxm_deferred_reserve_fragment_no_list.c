// sceGxmReserveFragmentDefaultUniformBuffer outside of a list, for a deferred context with both programs that has
// recorded no list yet. It's refused, the output stays as it was, and no callback is asked for memory.
// gxm_deferred_reserve_fragment_after_list has the same after a list has ended.
// gxm_deferred_reserve_fragment_no_program has a list without a fragment program, and
// gxm_deferred_reserve_fragment_no_list_no_program has neither of them.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    const SceGxmDeferredContextParams params = context_params();
    create_context(&params);
    sceGxmSetVertexProgram(deferred, small_vertex);
    sceGxmSetFragmentProgram(deferred, fragment);
    void *buffer = own_memory;
    PRINT("reserve fragment uniforms outside of a list",
          sceGxmReserveFragmentDefaultUniformBuffer(deferred, &buffer));
    PRINT("the output stays as it was", buffer == own_memory);
    print_no_calls();
    PRINT("destroy the context", sceGxmDestroyDeferredContext(deferred));

    test_exit();
    return 0;
}
