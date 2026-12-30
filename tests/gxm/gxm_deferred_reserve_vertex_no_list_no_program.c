// sceGxmReserveVertexDefaultUniformBuffer outside of a list, for a deferred context that has a fragment program but no
// vertex program. The error is the one for the missing list and not the one for the missing program, so the list is
// checked first. gxm_deferred_reserve_vertex_no_list and gxm_deferred_reserve_vertex_no_program have only one of them
// missing.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    const SceGxmDeferredContextParams params = context_params();
    create_context(&params);
    sceGxmSetFragmentProgram(deferred, fragment);
    void *buffer = own_memory;
    PRINT("reserve vertex uniforms without a list and a vertex program",
          sceGxmReserveVertexDefaultUniformBuffer(deferred, &buffer));
    PRINT("the output stays as it was", buffer == own_memory);
    print_no_calls();
    PRINT("destroy the context", sceGxmDestroyDeferredContext(deferred));

    test_exit();
    return 0;
}
