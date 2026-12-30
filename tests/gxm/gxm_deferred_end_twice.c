// sceGxmEndCommandList again after a list has ended. It's refused, the output stays as it was, and the context goes on
// where it was: the get functions still say so, and the next list has its uniform buffers there and calls no callback.
// The lists are never executed, so the GPU doesn't take part.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    char *places[KIND_COUNT];
    record_in_own_memory(places);

    SceGxmCommandList list;
    sceClibMemset(&list, 0x55, sizeof(list));
    const SceGxmCommandList before = list;
    start_case(ENOUGH);
    PRINT_REFUSED(sceGxmEndCommandList(deferred, &list), "end it again");
    PRINT("the output stays as it was", sceClibMemcmp(&list, &before, sizeof(list)) == 0);
    print_no_calls();
    print_goes_on("after it", places);
    PRINT("destroy the context", sceGxmDestroyDeferredContext(deferred));
    test_exit();
    return 0;
}
