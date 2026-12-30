// sceGxmSetDeferredContextVdmBuffer with NULL for the context.
#include "deferred_context.h"

int main(void) {
    set_up();
    PRINT("set the commands memory of NULL", sceGxmSetDeferredContextVdmBuffer(NULL, memory, SMALLEST));

    test_exit();
    return 0;
}
