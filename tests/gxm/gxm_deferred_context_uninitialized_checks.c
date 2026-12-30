// sceGxmCreateDeferredContext with too little host memory before sceGxmInitialize, which shows that the check for an
// initialized libgxm comes first. gxm_deferred_context_uninitialized has the same with valid parameters, and
// gxm_deferred_context_checks has too little host memory after sceGxmInitialize.
#include "deferred_context.h"

int main(void) {
    SceGxmDeferredContextParams params = valid_params();
    params.hostMemSize = HOST_SIZE - 4;
    create("a context with too little host memory", &params);

    test_exit();
    return 0;
}
