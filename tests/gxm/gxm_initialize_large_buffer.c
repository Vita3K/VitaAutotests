// sceGxmInitialize with a parameter buffer of 256 MiB, which is more than all of the memory that it comes from. Then
// with one of the default size, which has to work after the failed call.
#include <psp2/gxm.h>

#include "test.h"

#define MIB 0x100000

static void display_callback(const void *data) {
    (void)data;
}

static int initialize(unsigned int buffer_size) {
    const SceGxmInitializeParams params = {
        .displayQueueMaxPendingCount = 2,
        .displayQueueCallback = display_callback,
        .displayQueueCallbackDataSize = 4,
        .parameterBufferSize = buffer_size,
    };
    return sceGxmInitialize(&params);
}

int main(void) {
    PRINT("a buffer of 256 MiB", initialize(256 * MIB));
    PRINT("terminate", sceGxmTerminate());
    PRINT("a buffer of the default size", initialize(SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE));
    PRINT("terminate again", sceGxmTerminate());

    test_exit();
    return 0;
}
