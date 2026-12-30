// sceGxmDestroyDeferredContext with NULL after sceGxmTerminate
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    stop_libgxm();
    PRINT("destroy NULL", sceGxmDestroyDeferredContext(NULL));

    test_exit();
    return 0;
}
