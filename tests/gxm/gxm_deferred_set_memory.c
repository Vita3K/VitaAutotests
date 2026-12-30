// Checks the memory that an app gives a deferred context itself, at its creation or with the set functions, and where
// the get functions say that the free memory starts. The lists are never executed, so the GPU doesn't take part.
// - "created": a context that is created with memory. The get functions give the start of each memory, and a list with
//   a draw calls no callback and has its uniform buffers there. The next list goes on where the get functions say
// - "set": the same after the set functions gave it other memory
// - "taken away": after NULL with a size of 0 the get functions give NULL. The next list asks the callbacks, and the
//   one after it goes on there. "Taken away again" is the same for this memory of the callbacks
// A list goes on at the expected place when its uniform buffers start where the get functions said before it. How much
// it uses isn't printed, only that it's at least what the uniforms need and that it ends inside of the memory.
// render_command_list_memory executes lists that were recorded behind each other in the same memory, which shows that
// the second one leaves the commands of the first one alone. gxm_deferred_smallest_memory has the smallest memory. The
// other tests whose names start with gxm_deferred_set_ and gxm_deferred_get_ have what these functions refuse, and
// gxm_deferred_context_checks has what the creation refuses.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    char *places[KIND_COUNT];
    create_with_memory(KIND_BYTES, places);
    print_goes_on("created", places);
    print_goes_on("created, second list", places);

    for (int kind = 0; kind < KIND_COUNT; kind++)
        places[kind] = own_place(KIND_COUNT + kind, KIND_BYTES);
    set_all("set", places, KIND_BYTES);
    print_goes_on("set", places);
    print_goes_on("set, second list", places);

    char *const nothing[KIND_COUNT] = { NULL };
    set_all("taken away", nothing, 0);
    print_free("taken away", nothing);
    record_from("taken away", given, places);
    print_goes_on("taken away, second list", places);
    set_all("taken away again", nothing, 0);
    print_free("taken away again", nothing);
    record_from("taken away again", given, places);
    print_goes_on("taken away again, second list", places);
    PRINT("destroy the context", sceGxmDestroyDeferredContext(deferred));
    test_exit();
    return 0;
}
