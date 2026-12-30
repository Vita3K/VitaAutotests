// sceGxmCreateDeferredContext without the callback for fragments, for a context without memory and with nothing else
// wrong. gxm_deferred_context_null_fragment_callback_own_memory has the same for a context that gets memory from the
// app, and gxm_deferred_context_null_fragment_callback_checks has other wrong parameters too.
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    SceGxmDeferredContextParams params = valid_params();
    params.fragmentCallback = NULL;
    create("no fragment callback", &params);

    test_exit();
    return 0;
}
