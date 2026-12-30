// sceGxmReserveFragmentDefaultUniformBuffer with NULL for the output between two draws of a list, which a scene then
// executes. The call is refused, and the second draw has the viewport, the programs and the vertices that were set
// before it. The same list in other colors without the call comes first. gxm_deferred_reserve_null_output_fragment
// shows that such a list uses the same memory.
#include "refused_calls.h"

static void reserve_without_output(void) {
    PRINT_REFUSED(sceGxmReserveFragmentDefaultUniformBuffer(recorder, NULL),
                  "reserve fragment uniforms without an output");
}

int main(void) {
    test_refused_calls(reserve_without_output);
    test_exit();
    return 0;
}
