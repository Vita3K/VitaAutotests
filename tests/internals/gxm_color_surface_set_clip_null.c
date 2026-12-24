// Whether sceGxmColorSurfaceSetClip on a NULL surface comes back. The call returns no result, so the
// test prints a line before the call and one after it. libgxm is initialized around the call, and no
// memory is mapped. The call faults, so the process ends and the output stops at the line before the
// call, without DONE.
#include <psp2/gxm.h>

#include "test.h"

static void display_callback(const void *data) {
    (void)data;
}

static int initialize(void) {
    SceGxmInitializeParams init = { 0 };
    init.displayQueueMaxPendingCount = 2;
    init.displayQueueCallback = display_callback;
    init.displayQueueCallbackDataSize = 4;
    init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    return sceGxmInitialize(&init);
}

int main(void) {
    const int init = initialize();
    PRINT("initialize libgxm", init);
    if (init < 0)
        test_exit();
    PRINT("set clip on a NULL surface: start", 1);
    sceGxmColorSurfaceSetClip(NULL, 8, 16, 31, 47);
    PRINT("set clip on a NULL surface: returned", 1);
    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
