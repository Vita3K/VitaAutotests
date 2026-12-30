// sceGxmDestroyDeferredContext with NULL. gxm_deferred_context_destroy_checks has the call with a context of the other
// kind.
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    PRINT("destroy NULL", sceGxmDestroyDeferredContext(NULL));

    test_exit();
    return 0;
}
