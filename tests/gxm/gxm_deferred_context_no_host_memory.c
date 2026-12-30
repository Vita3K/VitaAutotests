// sceGxmCreateDeferredContext without host memory: NULL and a size of 0. The error is the one for NULL and not the one
// for the size, so NULL is checked first. gxm_deferred_context_null_host_memory has NULL with a size that is right, and
// gxm_deferred_context_checks has a size that is too small.
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    SceGxmDeferredContextParams params = valid_params();
    params.hostMem = NULL;
    params.hostMemSize = 0;
    create("no host memory", &params);

    test_exit();
    return 0;
}
