// sceGxmBeginCommandList with NULL for the context.
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    PRINT("begin a list of NULL", sceGxmBeginCommandList(NULL));

    test_exit();
    return 0;
}
