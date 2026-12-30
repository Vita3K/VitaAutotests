// sceGxmCreateDeferredContext without the callback for vertices, for a context that gets memory of each kind from the
// app and with nothing else wrong. gxm_deferred_context_null_vertex_callback has the same for a context without memory.
#include "deferred_context.h"

int main(void) {
    set_up();
    const SceGxmDeferredContextParams params = wrong_params(FAULT(NULL_CALLBACKS + VERTEX));
    create("no vertex callback, with all three memories", &params);

    test_exit();
    return 0;
}
