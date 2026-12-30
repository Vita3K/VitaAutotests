// The smallest memory that a deferred context takes, 1 KiB of each kind, at its creation and from the set functions.
// The get functions give it back. A list is recorded in it without a call of a callback, and stays inside of it. The
// uniform buffers of the small programs are at the start of the vertex and the fragment memory. The list has no draw,
// because how much memory a draw takes is up to libgxm. It's never executed, so the GPU doesn't take part.
// gxm_deferred_set_memory has more memory and lists with draws. gxm_deferred_context_checks and the tests whose names
// start with gxm_deferred_set_small_ show that less is refused.
#include "deferred_memory.h"

// The calls of the callbacks count from before the context got this memory
static void use(const char *name, char *const places[KIND_COUNT]) {
    print_free(name, places);
    PRINT_NEEDED(sceGxmBeginCommandList(deferred), "%s: begin a list", name);
    sceGxmSetVertexProgram(deferred, small_vertex);
    sceGxmSetFragmentProgram(deferred, fragment);
    for (int kind = VERTEX; kind < KIND_COUNT; kind++) {
        void *buffer = NULL;
        PRINT_NEEDED(reserve_buffer(kind, &buffer), "%s: reserve %s uniforms", name, kind_names[kind]);
        PRINTF(buffer == places[kind], "%s: %s uniforms at the start of the memory", name, kind_names[kind]);
    }
    SceGxmCommandList list;
    PRINT_NEEDED(render_end_list(deferred, &list), "%s: end it without a draw", name);
    // The free place may still be the start, because nothing was drawn, and it's the end when all of it is used
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        void *place = deferred;
        PRINTF(get_memory(deferred, kind, &place), "%s: get the %s memory after it", name, kind_names[kind]);
        PRINTF((unsigned int)place >= (unsigned int)places[kind] &&
                   (unsigned int)place <= (unsigned int)places[kind] + KIB,
               "%s: the list stayed in the %s memory", name, kind_names[kind]);
    }
    print_no_calls();
}

int main(void) {
    set_up_memory_and_programs();
    char *places[KIND_COUNT];
    create_with_memory(KIB, places);
    use("created", places);

    for (int kind = 0; kind < KIND_COUNT; kind++)
        places[kind] = own_place(KIND_COUNT + kind, KIB);
    start_case(ENOUGH);
    set_all("set", places, KIB);
    use("set", places);
    PRINT("destroy the context", sceGxmDestroyDeferredContext(deferred));
    test_exit();
    return 0;
}
