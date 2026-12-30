// The set and get functions for the memory of deferred contexts refuse an immediate context, and the get functions
// leave their output as it was. The memory for the set functions is as large as what the context has, so nothing else
// is wrong.
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    SceGxmContext *const context = create_immediate_to_use();
    void *rings;
    PRINT_NEEDED(alloc_memory(RINGS, &rings), "allocate other memory for it");
    PRINT_NEEDED(sceGxmMapMemory(rings, RINGS, SCE_GXM_MEMORY_ATTRIB_RW), "map this memory");

    void *place = host_memory;
    PRINT("set the commands memory", sceGxmSetDeferredContextVdmBuffer(context, rings, COMMANDS_RING));
    PRINT("get the commands memory", sceGxmGetDeferredContextVdmBuffer(context, &place));
    PRINT("the output stays as it was", place == host_memory);

    place = host_memory;
    PRINT("set the vertex memory",
          sceGxmSetDeferredContextVertexBuffer(context, (char *)rings + COMMANDS_RING, VERTEX_RING));
    PRINT("get the vertex memory", sceGxmGetDeferredContextVertexBuffer(context, &place));
    PRINT("the output stays as it was", place == host_memory);

    place = host_memory;
    PRINT("set the fragment memory", sceGxmSetDeferredContextFragmentBuffer(
                                         context, (char *)rings + COMMANDS_RING + VERTEX_RING, FRAGMENT_RING));
    PRINT("get the fragment memory", sceGxmGetDeferredContextFragmentBuffer(context, &place));
    PRINT("the output stays as it was", place == host_memory);

    test_exit();
    return 0;
}
