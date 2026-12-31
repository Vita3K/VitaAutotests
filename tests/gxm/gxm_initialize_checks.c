// Which parameters sceGxmInitialize refuses. The valid ones are no flags, a callback, two entries of the display queue
// with 4 bytes of data each, and the default size of the parameter buffer. Each case changes some of that. When it
// works, libgxm is terminated again, and a line at the end says whether libgxm stayed uninitialized after all the
// others. The cases:
// - flags: each bit alone, and bits 16 and 17 together
// - a parameter buffer of the default size and 4 bytes, 4 KiB, 128 KiB or 256 KiB more
// - small parameter buffers: one without a size, and ones of 256 KiB, 512 KiB and 768 KiB
// - a display queue with no, one, 16 and 17 entries, with 0 and 1 bytes of data, and with 512 bytes of data and more
//   for all of its entries together
// - no callback, so no display queue: without entries and data, with 17 entries, and with more than 512 bytes of data
// - NULL parameters when libgxm is initialized already. gxm_initialize_twice has the cases with NULL when it isn't, and
//   with valid parameters when it is
// gxm_initialize_large_buffer has a parameter buffer that is too large.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define KIB 0x400

static int left_initialized;

static void display_callback(const void *data) {
    (void)data;
}

static SceGxmInitializeParams valid_params(void) {
    const SceGxmInitializeParams params = {
        .displayQueueMaxPendingCount = 2,
        .displayQueueCallback = display_callback,
        .displayQueueCallbackDataSize = 4,
        .parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE,
    };
    return params;
}

static void initialize(const char *name, const SceGxmInitializeParams *params) {
    const int result = sceGxmInitialize(params);
    PRINTF(result, "%s", name);
    const int terminated = sceGxmTerminate();
    if (result != 0) {
        left_initialized += (unsigned int)terminated != SCE_GXM_ERROR_UNINITIALIZED;
        return;
    }
    PRINTF(terminated, "%s: terminate", name);
    // The next call would only say that libgxm is initialized already
    if (terminated != 0)
        test_exit();
}

static void initialize_with_flags(unsigned int flags) {
    SceGxmInitializeParams params = valid_params();
    params.flags = flags;
    char name[32];
    sceClibSnprintf(name, sizeof(name), "flags 0x%X", flags);
    initialize(name, &params);
}

static void initialize_with_buffer(const char *name, unsigned int size) {
    SceGxmInitializeParams params = valid_params();
    params.parameterBufferSize = size;
    initialize(name, &params);
}

static void initialize_with_queue(SceGxmDisplayQueueCallback *callback, unsigned int entries, unsigned int data_size) {
    SceGxmInitializeParams params = valid_params();
    params.displayQueueCallback = callback;
    params.displayQueueMaxPendingCount = entries;
    params.displayQueueCallbackDataSize = data_size;
    char name[80];
    sceClibSnprintf(name, sizeof(name), "%s, entries: %u, bytes of each: %u",
                    callback != NULL ? "callback" : "no callback", entries, data_size);
    initialize(name, &params);
}

int main(void) {
    initialize_with_flags(0);
    for (int bit = 0; bit < 32; bit++)
        initialize_with_flags(1u << bit);
    initialize_with_flags(0x30000);

    initialize_with_buffer("parameter buffer, 4 bytes more", SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE + 4);
    initialize_with_buffer("parameter buffer, 4 KiB more", SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE + 4 * KIB);
    initialize_with_buffer("parameter buffer, 128 KiB more", SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE + 128 * KIB);
    initialize_with_buffer("parameter buffer, 256 KiB more", SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE + 256 * KIB);
    initialize_with_buffer("parameter buffer of size 0", 0);
    initialize_with_buffer("parameter buffer of 256 KiB", 256 * KIB);
    initialize_with_buffer("parameter buffer of 512 KiB", 512 * KIB);
    initialize_with_buffer("parameter buffer of 768 KiB", 768 * KIB);

    static const struct {
        unsigned int entries, data_size;
    } queues[] = {
        { 0, 4 }, { 1, 4 },   { 16, 4 },  { 17, 4 },  { 2, 0 },   { 2, 1 },
        { 1, 512 }, { 1, 516 }, { 2, 256 }, { 2, 260 }, { 16, 32 }, { 16, 36 },
    };
    for (unsigned int i = 0; i < sizeof(queues) / sizeof(*queues); i++)
        initialize_with_queue(display_callback, queues[i].entries, queues[i].data_size);
    initialize_with_queue(NULL, 0, 0);
    initialize_with_queue(NULL, 17, 4);
    initialize_with_queue(NULL, 2, 260);

    PRINT("refused calls that left libgxm initialized", left_initialized);

    const SceGxmInitializeParams params = valid_params();
    PRINT("initialize", sceGxmInitialize(&params));
    // Last, in case the call reads them first
    PRINT("initialize again with NULL parameters", sceGxmInitialize(NULL));

    test_exit();
    return 0;
}
