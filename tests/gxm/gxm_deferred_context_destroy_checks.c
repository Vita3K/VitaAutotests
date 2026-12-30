// What sceGxmDestroyDeferredContext returns for an immediate context, which can still be destroyed after that.
// gxm_deferred_context_destroy_scenes shows that such a context stays usable, gxm_context_destroy_checks has the same
// for sceGxmDestroyContext, and gxm_deferred_context_destroy_null has the call with NULL.
#include "deferred_context.h"

int main(void) {
    start_libgxm();

    SceGxmContext *const context = create_immediate_to_use();
    // Without an error the context may be gone
    PRINT_REFUSED(sceGxmDestroyDeferredContext(context), "destroy it as a deferred one");
    PRINT("destroy it", sceGxmDestroyContext(context));

    test_exit();
    return 0;
}
