// The set and get functions for the memory of a deferred context between two draws of a list, which a scene then
// executes. They are refused, and the second draw has the viewport, the programs and the vertices that were set before
// it. The same list in other colors without the calls comes first. gxm_deferred_set_in_list shows that such a list uses
// the same memory.
#include "refused_calls.h"

static int worked;

static void print_refused(const char *name, int error) {
    PRINT(name, error);
    worked |= error >= 0;
}

static void set_and_get_memory(void) {
    print_refused("set the commands memory", sceGxmSetDeferredContextVdmBuffer(
                                                 recorder, list_ring(UNUSED_PLACE, LIST_COMMANDS), LIST_RING));
    print_refused("set the vertex memory", sceGxmSetDeferredContextVertexBuffer(
                                               recorder, list_ring(UNUSED_PLACE, LIST_VERTEX), LIST_RING));
    print_refused("set the fragment memory", sceGxmSetDeferredContextFragmentBuffer(
                                                 recorder, list_ring(UNUSED_PLACE, LIST_FRAGMENT), LIST_RING));
    void *place = NULL;
    print_refused("get the commands memory", sceGxmGetDeferredContextVdmBuffer(recorder, &place));
    print_refused("get the vertex memory", sceGxmGetDeferredContextVertexBuffer(recorder, &place));
    print_refused("get the fragment memory", sceGxmGetDeferredContextFragmentBuffer(recorder, &place));
    // The commands of such a list could go on in memory that the GPU doesn't find
    if (worked)
        test_exit();
}

int main(void) {
    test_refused_calls(set_and_get_memory);
    test_exit();
    return 0;
}
