// sceGxmCreateDeferredContext with NULL for the parameters. gxm_deferred_context_checks has the checks of what they
// contain.
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    create("NULL parameters", NULL);

    test_exit();
    return 0;
}
