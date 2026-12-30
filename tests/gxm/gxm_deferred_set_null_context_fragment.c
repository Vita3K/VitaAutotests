// sceGxmSetDeferredContextFragmentBuffer with NULL for the context.
#include "deferred_context.h"

int main(void) {
    set_up();
    PRINT("set the fragment memory of NULL", sceGxmSetDeferredContextFragmentBuffer(NULL, memory, SMALLEST));

    test_exit();
    return 0;
}
