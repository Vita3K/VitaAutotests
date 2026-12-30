// sceGxmBeginCommandList between two draws of a list, which a scene then executes. The call is refused, and the second
// draw has the viewport, the programs and the vertices that were set before it. The same list in other colors without
// the call comes first. gxm_deferred_begin_twice shows that such a list uses the same memory.
#include "refused_calls.h"

static void begin_again(void) {
    PRINT_REFUSED(sceGxmBeginCommandList(recorder), "begin again");
}

int main(void) {
    test_refused_calls(begin_again);
    test_exit();
    return 0;
}
