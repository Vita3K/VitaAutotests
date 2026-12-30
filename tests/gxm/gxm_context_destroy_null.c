// sceGxmDestroyContext with NULL. gxm_context_destroy_checks has the call with a context of the other kind.
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    PRINT("destroy NULL", sceGxmDestroyContext(NULL));

    test_exit();
    return 0;
}
