// sceGxmEndCommandList with NULL for the list, between two draws. It's refused, and the context still records: another
// call ends the list, whose uniform buffers and the free memory behind it are where they are for the same list without
// this call. The lists are never executed, so the GPU doesn't take part. render_command_list_refused_end executes such
// lists. gxm_deferred_begin_twice and gxm_deferred_set_in_list have the same for the other calls that are refused in a
// list, and gxm_deferred_end_twice the end of a list that has ended.
#include "deferred_memory.h"

static void end_without_list(void) {
    PRINT_REFUSED(sceGxmEndCommandList(deferred, NULL), "end it without a list");
}

int main(void) {
    set_up_memory_and_programs();
    refuse_between_draws(end_without_list);
    test_exit();
    return 0;
}
