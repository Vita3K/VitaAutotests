// sceGxmReserveVertexDefaultUniformBuffer with NULL for the output, in a list of a deferred context that has a fragment
// program but no vertex program. The error is the one for NULL and not the one for the missing program, so the output
// is checked first. gxm_deferred_reserve_null_output_vertex has NULL with both programs, and
// gxm_deferred_reserve_vertex_no_program has an output without a vertex program.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    begin_list_with(NULL, fragment);
    PRINT_REFUSED(sceGxmReserveVertexDefaultUniformBuffer(deferred, NULL),
                  "reserve vertex uniforms without an output and a vertex program");
    print_no_calls();
    end_and_destroy();

    test_exit();
    return 0;
}
