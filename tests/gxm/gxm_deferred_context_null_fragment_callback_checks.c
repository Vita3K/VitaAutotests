// sceGxmCreateDeferredContext without the callback for fragments, together with each wrong parameter of the table in
// gxm_deferred_context_checks. This shows the order of the checks where the errors differ. Nothing else is NULL here,
// the tests whose names end in _memory_checks have a missing callback together with NULL for the memory for commands,
// vertices or fragments. gxm_deferred_context_null_fragment_callback has this callback missing with nothing else wrong.
#include "deferred_context.h"

int main(void) {
    set_up();
    create_with_null(NULL_CALLBACKS + FRAGMENT);

    test_exit();
    return 0;
}
