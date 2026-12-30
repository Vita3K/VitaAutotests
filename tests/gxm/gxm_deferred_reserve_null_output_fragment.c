// sceGxmReserveFragmentDefaultUniformBuffer with NULL for the output, between two draws of a list. It's refused, and
// the list goes on: its uniform buffers and the free memory behind it are where they are for the same list without this
// call. The lists are never executed, so the GPU doesn't take part. render_command_list_refused_reserve_fragment
// executes such lists. The tests with the same name and _no_memory, _no_list and _no_program have NULL when something
// else is missing too.
#include "deferred_memory.h"

static void reserve_without_output(void) {
    PRINT_REFUSED(sceGxmReserveFragmentDefaultUniformBuffer(deferred, NULL),
                  "reserve fragment uniforms without an output");
}

int main(void) {
    set_up_memory_and_programs();
    refuse_between_draws(reserve_without_output);
    test_exit();
    return 0;
}
