// sceGxmCreateDeferredContext with NULL and a size for the host memory, for a context that gets memory of each kind
// from the app and with nothing else wrong. gxm_deferred_context_null_host_memory has the same for a context without
// memory.
#include "deferred_context.h"

int main(void) {
    set_up();
    SceGxmDeferredContextParams params = wrong_params(0);
    params.hostMem = NULL;
    create("NULL host memory, with all three memories", &params);

    test_exit();
    return 0;
}
