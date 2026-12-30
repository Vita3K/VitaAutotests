// sceGxmCreateDeferredContext with a NULL output, for a context that gets memory of each kind from the app and with
// nothing else wrong. gxm_deferred_context_null_output has the same for a context without memory.
#include "deferred_context.h"

int main(void) {
    set_up();
    const SceGxmDeferredContextParams params = wrong_params(0);
    PRINT("NULL output, with all three memories", sceGxmCreateDeferredContext(&params, NULL));

    test_exit();
    return 0;
}
