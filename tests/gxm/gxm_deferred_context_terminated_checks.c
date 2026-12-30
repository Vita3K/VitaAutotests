// sceGxmCreateDeferredContext with too little host memory, before and after sceGxmTerminate, which shows that the check
// for an initialized libgxm comes first. gxm_deferred_context_terminated has the same with valid parameters.
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    SceGxmDeferredContextParams params = valid_params();
    params.hostMemSize = HOST_SIZE - 4;
    create("a context with too little host memory", &params);

    stop_libgxm();
    create("a context with too little host memory after that", &params);

    test_exit();
    return 0;
}
