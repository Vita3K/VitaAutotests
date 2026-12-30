// sceGxmReserveFragmentDefaultUniformBuffer in a list of a deferred context that has no program at all yet. It's
// refused, the output stays as it was, and no callback is asked for memory. The list goes on after it, and a draw works
// when both programs are set. The list is never executed, so the GPU doesn't take part.
// gxm_deferred_reserve_fragment_no_program has a list with a vertex program.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    begin_list_with(NULL, NULL);
    // No uniform buffer starts at the context
    void *buffer = deferred;
    PRINT_REFUSED(sceGxmReserveFragmentDefaultUniformBuffer(deferred, &buffer),
                  "reserve fragment uniforms without any program");
    PRINT("the output stays as it was", buffer == deferred);
    print_no_calls();

    sceGxmSetVertexProgram(deferred, small_vertex);
    sceGxmSetFragmentProgram(deferred, fragment);
    PRINT_NEEDED(sceGxmSetVertexStream(deferred, 0, vertices), "set the vertex stream");
    void *last[KIND_COUNT];
    draw_first(last);
    end_after_draw(last);

    test_exit();
    return 0;
}
