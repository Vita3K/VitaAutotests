// sceGxmReserveFragmentDefaultUniformBuffer outside of a list, for a deferred context that has a vertex program but no
// fragment program. The error is the one for the missing list and not the one for the missing program, so the list is
// checked first. gxm_deferred_reserve_fragment_no_list and gxm_deferred_reserve_fragment_no_program have only one of
// them missing.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    const SceGxmDeferredContextParams params = context_params();
    create_context(&params);
    sceGxmSetVertexProgram(deferred, small_vertex);
    void *buffer = own_memory;
    PRINT("reserve fragment uniforms without a list and a fragment program",
          sceGxmReserveFragmentDefaultUniformBuffer(deferred, &buffer));
    PRINT("the output stays as it was", buffer == own_memory);
    print_no_calls();
    PRINT("destroy the context", sceGxmDestroyDeferredContext(deferred));

    test_exit();
    return 0;
}
