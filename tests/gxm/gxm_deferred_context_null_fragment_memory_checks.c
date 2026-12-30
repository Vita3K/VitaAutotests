// sceGxmCreateDeferredContext with NULL and a size for the memory for fragments, together with each wrong parameter of
// the table in gxm_deferred_context_checks, and with each missing callback. This shows the order of the checks where
// the errors differ. Left out are the pairs that can't be made, because NULL can't be unaligned or overlap, NULL for
// two of these memories, because both give the same error, and NULL for the host memory, which
// gxm_deferred_context_null_host_memory and gxm_deferred_context_no_host_memory have without any of these.
// gxm_deferred_context_null_fragment_memory has this one with nothing else wrong.
#include "deferred_context.h"

int main(void) {
    set_up();
    create_with_null(NULL_MEMORIES + FRAGMENT);

    test_exit();
    return 0;
}
