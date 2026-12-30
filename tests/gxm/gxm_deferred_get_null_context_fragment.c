// sceGxmGetDeferredContextFragmentBuffer with NULL for the context. It's refused, and the output stays as it was.
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    void *place = host_memory;
    PRINT("get the fragment memory of NULL", sceGxmGetDeferredContextFragmentBuffer(NULL, &place));
    PRINT("the output stays as it was", place == host_memory);

    test_exit();
    return 0;
}
