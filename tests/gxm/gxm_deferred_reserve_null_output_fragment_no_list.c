// sceGxmReserveFragmentDefaultUniformBuffer with NULL for the output, outside of a list of a deferred context that has
// programs. The error is the one for NULL and not the one for the missing list, so the output is checked first.
// gxm_deferred_reserve_null_output_fragment has NULL in a list, and gxm_deferred_reserve_fragment_no_list has an output
// outside of one.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    const SceGxmDeferredContextParams params = context_params();
    create_context(&params);
    sceGxmSetVertexProgram(deferred, small_vertex);
    sceGxmSetFragmentProgram(deferred, fragment);
    PRINT_REFUSED(sceGxmReserveFragmentDefaultUniformBuffer(deferred, NULL),
                  "reserve fragment uniforms without an output and a list");
    print_no_calls();
    PRINT("destroy the context", sceGxmDestroyDeferredContext(deferred));

    test_exit();
    return 0;
}
