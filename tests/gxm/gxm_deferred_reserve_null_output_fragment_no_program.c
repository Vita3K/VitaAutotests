// sceGxmReserveFragmentDefaultUniformBuffer with NULL for the output, in a list of a deferred context that has a vertex
// program but no fragment program. The error is the one for NULL and not the one for the missing program, so the output
// is checked first. gxm_deferred_reserve_null_output_fragment has NULL with both programs, and
// gxm_deferred_reserve_fragment_no_program has an output without a fragment program.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    begin_list_with(small_vertex, NULL);
    PRINT_REFUSED(sceGxmReserveFragmentDefaultUniformBuffer(deferred, NULL),
                  "reserve fragment uniforms without an output and a fragment program");
    print_no_calls();
    end_and_destroy();

    test_exit();
    return 0;
}
