// sceGxmReserveVertexDefaultUniformBuffer in a list of a deferred context that has a fragment program but no vertex
// program. It's refused, the output stays as it was, and no callback is asked for memory. The uniforms of the fragment
// program can be reserved after it. gxm_deferred_reserve_vertex_no_programs has a list without any program,
// gxm_deferred_reserve_vertex_no_list has both programs but no list, and gxm_deferred_reserve_vertex_no_list_no_program
// has neither a list nor a vertex program.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    begin_list_with(NULL, fragment);
    // No uniform buffer starts at the context
    void *buffer = deferred;
    PRINT_REFUSED(sceGxmReserveVertexDefaultUniformBuffer(deferred, &buffer),
                  "reserve vertex uniforms without a vertex program");
    PRINT("the output stays as it was", buffer == deferred);
    print_no_calls();
    reserve_needed("fragment", FRAGMENT, needed[FRAGMENT], &buffer);
    end_and_destroy();

    test_exit();
    return 0;
}
