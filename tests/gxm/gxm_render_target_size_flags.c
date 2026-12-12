// What sceGxmGetRenderTargetMemSize reports for the render target flags. No render target is made.
// libgxm is initialized four times: with a display queue 2, 1 and 4 frames deep, and with none.
// With the queue 2 deep, the cases, each 960 by 544 with one scene per frame unless said:
// - each single flag bit from 0x1 to 0x80, and 0xC
// - flag 0x2 with tile counts in bits 8 to 11 (across) and 12 to 15 (down): 1 by 1, 2 by 1,
//   1 by 2, 2 by 2, 4 by 4, 5 by 1, 1 by 5 and 0 by 2 for 1024 by 1024, then 2 by 2 for 960 by
//   544, 4 by 4 for 4096 by 4096, 2 by 1 for 4096 by 1024, 2 by 2 for 2048 by 2048 with 2 scenes
//   per frame and with 4X multisampling, and tile counts 2 by 2 without flag 0x2
// - flag 0x1 for 1024 by 1024 with 4X multisampling, and flags 0x1 and 0x2 with 2 by 2 tiles
// - sizes with no flags: 33 by 33, 1024 by 1024, 1280 by 720, 4096 by 32 and 32 by 4096, and
//   1280 by 720 with 4X multisampling and 8 scenes per frame
// With each queue depth and with no queue: flag 0x10 for the valid parameters, with 2 scenes per
// frame, with 4X multisampling, and with flag 0x2 and 2 by 2 tiles for 1024 by 1024.
//
// On a PS Vita TV on firmware 3.65 flags 0x1 and 0x10 leave the size as it is with no flags, and
// 0x2 alone, 0x4, 0x8, 0x20, 0x40, 0x80 and 0xC give 0x805B0003 (INVALID_VALUE). With flag 0x2,
// 1024 by 1024 takes 2 by 1 and 1 by 2 tiles (0x5D000) and 2 by 2 and 4 by 4 (0x33000, as with no
// flags), and 1 by 1, a count of 0 or 5, a size the tiles don't divide into multiples of 128, a
// tile over 1024 pixels, multisampling and tile counts without flag 0x2 give INVALID_VALUE. Flag
// 0x10 changes the size only with the queue 4 deep and 2 scenes per frame (0x49000 for 0x47000),
// and gives INVALID_VALUE with no queue.
#include <psp2/gxm.h>

#include "test.h"

static void display_callback(const void *data) {
    (void)data;
}

// Initializes libgxm with a display queue this deep, or with none for 0
static int initialize(unsigned int pending) {
    SceGxmInitializeParams init = { 0 };
    if (pending) {
        init.displayQueueMaxPendingCount = pending;
        init.displayQueueCallback = display_callback;
        init.displayQueueCallbackDataSize = 4;
    }
    init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    return sceGxmInitialize(&init);
}

// Prints the driver memory size for the parameters, or the error
static void size_of(unsigned int flags, unsigned int width, unsigned int height,
                    unsigned int scenes, unsigned int multisample) {
    SceGxmRenderTargetParams params = { 0 };
    params.flags = flags;
    params.width = width;
    params.height = height;
    params.scenesPerFrame = scenes;
    params.multisampleMode = multisample;
    params.multisampleLocations = 0;
    params.driverMemBlock = -1;
    unsigned int size = 0;
    const int got = sceGxmGetRenderTargetMemSize(&params, &size);
    PRINTF(got == 0 ? size : (unsigned int)got, "flags 0x%04X, %u by %u, %u scenes, multisample %u: %s",
           flags, width, height, scenes, multisample, got == 0 ? "the size" : "the error");
}

// Flag 0x2 with the tile counts across and down
static unsigned int split(unsigned int x, unsigned int y) {
    return 0x2 | (x << 8) | (y << 12);
}

static void buffered(void) {
    size_of(0x10, 960, 544, 1, 0);
    size_of(0x10, 960, 544, 2, 0);
    size_of(0x10, 960, 544, 1, 2);
    size_of(0x10 | split(2, 2), 1024, 1024, 1, 0);
}

int main(void) {
    PRINT("initialize with a queue 2 deep", initialize(2));
    for (unsigned int flag = 0x1; flag <= 0x80; flag <<= 1)
        size_of(flag, 960, 544, 1, 0);
    size_of(0xC, 960, 544, 1, 0);

    size_of(split(1, 1), 1024, 1024, 1, 0);
    size_of(split(2, 1), 1024, 1024, 1, 0);
    size_of(split(1, 2), 1024, 1024, 1, 0);
    size_of(split(2, 2), 1024, 1024, 1, 0);
    size_of(split(4, 4), 1024, 1024, 1, 0);
    size_of(split(5, 1), 1024, 1024, 1, 0);
    size_of(split(1, 5), 1024, 1024, 1, 0);
    size_of(split(0, 2), 1024, 1024, 1, 0);
    size_of(split(2, 2), 960, 544, 1, 0);
    size_of(split(4, 4), 4096, 4096, 1, 0);
    size_of(split(2, 1), 4096, 1024, 1, 0);
    size_of(split(2, 2), 2048, 2048, 2, 0);
    size_of(split(2, 2), 2048, 2048, 1, 2);
    size_of(split(2, 2) & ~0x2u, 1024, 1024, 1, 0);

    size_of(0x1, 1024, 1024, 1, 2);
    size_of(0x1 | split(2, 2), 1024, 1024, 1, 0);

    size_of(0, 33, 33, 1, 0);
    size_of(0, 1024, 1024, 1, 0);
    size_of(0, 1280, 720, 1, 0);
    size_of(0, 4096, 32, 1, 0);
    size_of(0, 32, 4096, 1, 0);
    size_of(0, 1280, 720, 8, 2);

    buffered();
    PRINT("terminate", sceGxmTerminate());

    PRINT("initialize with a queue 1 deep", initialize(1));
    buffered();
    PRINT("terminate", sceGxmTerminate());

    PRINT("initialize with a queue 4 deep", initialize(4));
    buffered();
    PRINT("terminate", sceGxmTerminate());

    PRINT("initialize with no queue", initialize(0));
    buffered();
    PRINT("terminate", sceGxmTerminate());
    test_exit();
    return 0;
}
