// sceGxmSetDeferredContextVertexBuffer with NULL for the context.
#include "deferred_context.h"

int main(void) {
    set_up();
    PRINT("set the vertex memory of NULL", sceGxmSetDeferredContextVertexBuffer(NULL, memory, SMALLEST));

    test_exit();
    return 0;
}
