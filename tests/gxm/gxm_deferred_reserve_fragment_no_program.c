// sceGxmReserveFragmentDefaultUniformBuffer in a list of a deferred context that has a vertex program but no fragment
// program. It's refused, the output stays as it was, and no callback is asked for memory. The uniforms of the vertex
// program can be reserved after it. gxm_deferred_reserve_fragment_no_programs has a list without any program,
// gxm_deferred_reserve_fragment_no_list has both programs but no list, and
// gxm_deferred_reserve_fragment_no_list_no_program has neither a list nor a fragment program.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    begin_list_with(small_vertex, NULL);
    // No uniform buffer starts at the context
    void *buffer = deferred;
    PRINT_REFUSED(sceGxmReserveFragmentDefaultUniformBuffer(deferred, &buffer),
                  "reserve fragment uniforms without a fragment program");
    PRINT("the output stays as it was", buffer == deferred);
    print_no_calls();
    reserve_needed("vertex", VERTEX, needed[VERTEX], &buffer);
    end_and_destroy();

    test_exit();
    return 0;
}
