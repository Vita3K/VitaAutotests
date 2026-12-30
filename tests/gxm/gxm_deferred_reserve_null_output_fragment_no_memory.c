// sceGxmReserveFragmentDefaultUniformBuffer with NULL for the output, in a list of a deferred context with programs
// that has no fragment memory yet, when the callback for it would give nothing. The error is the one for NULL and not
// the one for the missing memory, and no callback is asked for memory, so the output is checked first.
// gxm_deferred_reserve_null_output_fragment has NULL for a context with memory, and gxm_deferred_callback_none_fragment
// has an output when the callback gives nothing.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    begin_with_programs();
    start_case(ENOUGH);
    answers[FRAGMENT] = NONE;
    PRINT_REFUSED(sceGxmReserveFragmentDefaultUniformBuffer(deferred, NULL),
                  "reserve fragment uniforms without an output and memory");
    print_no_calls();
    end_and_destroy();

    test_exit();
    return 0;
}
