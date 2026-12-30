// sceGxmCreateDeferredContext with valid parameters before sceGxmInitialize. gxm_deferred_context_uninitialized_checks
// has the same with a wrong parameter, and gxm_deferred_context_terminated the call after sceGxmTerminate.
#include "deferred_context.h"

int main(void) {
    const SceGxmDeferredContextParams params = valid_params();
    create("a context", &params);

    test_exit();
    return 0;
}
