// The set and get functions for the memory of a deferred context while it records a list. They are refused, the get
// functions leave their output as it was, and all of them come between two draws. The list goes on after them: its
// uniform buffers and the free memory behind it are where they are for the same list without these calls. The lists are
// never executed, so the GPU doesn't take part. render_command_list_refused_set executes such lists.
// gxm_deferred_begin_twice has the same for the start of another list, and gxm_deferred_end_null_list for the end of
// the list with NULL.
#include "deferred_memory.h"

static void refused_calls(void) {
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        // No memory starts at the context
        void *place = deferred;
        // The list could go on in this memory, so the next calls are safe after one that works
        PRINTF(set_memory(deferred, kind, own_place(KIND_COUNT + kind, KIND_BYTES), KIND_BYTES), "set the %s memory",
               kind_names[kind]);
        PRINTF(get_memory(deferred, kind, &place), "get the %s memory", kind_names[kind]);
        PRINTF(place == deferred, "get the %s memory: the output stays as it was", kind_names[kind]);
    }
}

int main(void) {
    set_up_memory_and_programs();
    refuse_between_draws(refused_calls);
    test_exit();
    return 0;
}
