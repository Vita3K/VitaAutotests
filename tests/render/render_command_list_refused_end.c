// sceGxmEndCommandList with NULL for the list between two draws, and with a list after them, which a scene then
// executes. The call with NULL is refused, and the second draw has the viewport, the programs and the vertices that
// were set before it. The same list in other colors without the call comes first. gxm_deferred_end_null_list shows that
// such a list uses the same memory.
#include "refused_calls.h"

static void end_without_list(void) {
    PRINT_REFUSED(sceGxmEndCommandList(recorder, NULL), "end it without a list");
}

int main(void) {
    test_refused_calls(end_without_list);
    test_exit();
    return 0;
}
