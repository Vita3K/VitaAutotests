// sceGxmBeginCommandList while the context records a list, between two draws. It's refused, and the list goes on: its
// uniform buffers and the free memory behind it are where they are for the same list without this call. The lists are
// never executed, so the GPU doesn't take part. render_command_list_refused_begin executes such lists.
// gxm_deferred_set_in_list has the same for the functions that set and get the memory.
#include "deferred_memory.h"

static void begin_again(void) {
    PRINT_REFUSED(sceGxmBeginCommandList(deferred), "begin again");
}

int main(void) {
    set_up_memory_and_programs();
    refuse_between_draws(begin_again);
    test_exit();
    return 0;
}
