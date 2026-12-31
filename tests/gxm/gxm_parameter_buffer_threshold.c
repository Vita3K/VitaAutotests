// sceGxmGetParameterBufferThreshold, which gives a size that is a bit smaller than the parameter buffer, for parameter
// buffers of several sizes. The first one is the smallest that sceGxmInitialize takes, see gxm_initialize_checks. It's
// also called before sceGxmInitialize and after sceGxmTerminate, where the output has to stay as it was, and last with
// NULL.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000
// What the output holds before each call
#define NOTHING 0x11111111

// vitasdk has a stub for it but no prototype
int sceGxmGetParameterBufferThreshold(unsigned int *threshold);

static void display_callback(const void *data) {
    (void)data;
}

static int initialize(unsigned int size) {
    const SceGxmInitializeParams params = {
        .displayQueueMaxPendingCount = 2,
        .displayQueueCallback = display_callback,
        .displayQueueCallbackDataSize = 4,
        .parameterBufferSize = size,
    };
    return sceGxmInitialize(&params);
}

// Ends the test when a step of the setup fails
static void step(const char *name, int result) {
    PRINT(name, result);
    if (result < 0)
        test_exit();
}

static void get_threshold(const char *name) {
    unsigned int threshold = NOTHING;
    PRINTF(sceGxmGetParameterBufferThreshold(&threshold), "%s: get the threshold", name);
    PRINTF(threshold, "%s: threshold", name);
}

int main(void) {
    get_threshold("not initialized");

    static const unsigned int sizes[] = {
        768 * KIB, 2 * MIB, 4 * MIB, SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE,
        SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE + 256 * KIB, 32 * MIB,
    };
    for (unsigned int i = 0; i < sizeof(sizes) / sizeof(*sizes); i++) {
        char name[32];
        sceClibSnprintf(name, sizeof(name), "buffer of %u KiB", sizes[i] / KIB);
        step(name, initialize(sizes[i]));
        get_threshold(name);
        step("terminate", sceGxmTerminate());
    }
    get_threshold("terminated");

    step("initialize", initialize(SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE));
    // Last, in case the call doesn't check it
    PRINT("NULL", sceGxmGetParameterBufferThreshold(NULL));

    test_exit();
    return 0;
}
