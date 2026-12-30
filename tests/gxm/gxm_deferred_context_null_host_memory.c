// sceGxmCreateDeferredContext with NULL and a size for the host memory, for a context without memory and with nothing
// else wrong. gxm_deferred_context_null_host_memory_own_memory has the same for a context that gets memory from the
// app, and gxm_deferred_context_no_host_memory has NULL without a size.
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    SceGxmDeferredContextParams params = valid_params();
    params.hostMem = NULL;
    create("NULL host memory", &params);

    test_exit();
    return 0;
}
