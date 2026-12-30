// sceGxmReserveVertexDefaultUniformBuffer with NULL for the output, in a list of a deferred context with programs that
// has no vertex memory yet, when the callback for it would give nothing. The error is the one for NULL and not the one
// for the missing memory, and no callback is asked for memory, so the output is checked first.
// gxm_deferred_reserve_null_output_vertex has NULL for a context with memory, and gxm_deferred_callback_none_vertex has
// an output when the callback gives nothing.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    begin_with_programs();
    start_case(ENOUGH);
    answers[VERTEX] = NONE;
    PRINT_REFUSED(sceGxmReserveVertexDefaultUniformBuffer(deferred, NULL),
                  "reserve vertex uniforms without an output and memory");
    print_no_calls();
    end_and_destroy();

    test_exit();
    return 0;
}
