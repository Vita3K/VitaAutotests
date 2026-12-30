// sceGxmCreateDeferredContext with a NULL output, for a context without memory and with nothing else wrong.
// gxm_deferred_context_null_output_own_memory has the same for a context that gets memory from the app, and
// gxm_deferred_context_null_output_overlap has it together with two memories that overlap.
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    const SceGxmDeferredContextParams params = valid_params();
    PRINT("NULL output", sceGxmCreateDeferredContext(&params, NULL));

    test_exit();
    return 0;
}
