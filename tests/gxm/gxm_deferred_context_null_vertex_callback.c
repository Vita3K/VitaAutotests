// sceGxmCreateDeferredContext without the callback for vertices, for a context without memory and with nothing else
// wrong. gxm_deferred_context_null_vertex_callback_own_memory has the same for a context that gets memory from the app,
// and gxm_deferred_context_null_vertex_callback_checks has other wrong parameters too.
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    SceGxmDeferredContextParams params = valid_params();
    params.vertexCallback = NULL;
    create("no vertex callback", &params);

    test_exit();
    return 0;
}
