// sceGxmCreateDeferredContext with valid parameters after sceGxmTerminate. gxm_deferred_context_terminated_checks has
// the same with a wrong parameter, and gxm_context_destroy_terminated and gxm_deferred_context_destroy_terminated have
// the functions that destroy contexts.
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    const SceGxmDeferredContextParams params = valid_params();
    create("a context", &params);

    stop_libgxm();
    create("a context after that", &params);

    test_exit();
    return 0;
}
