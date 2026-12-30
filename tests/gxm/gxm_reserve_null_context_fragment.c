// sceGxmReserveFragmentDefaultUniformBuffer with NULL for the context. It's refused, and the output stays as it was.
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    void *buffer = host_memory;
    PRINT("reserve fragment uniforms of NULL", sceGxmReserveFragmentDefaultUniformBuffer(NULL, &buffer));
    PRINT("the output stays as it was", buffer == host_memory);

    test_exit();
    return 0;
}
