// Which error sceGxmTransferDownscale gives for each kind of bad argument, and for a call with two of them.
//
// The memory is one 16 MiB USER_CDRAM_RW block that is mapped for reads and writes. The source is 2 MiB into it and the
// destination 8 MiB, so a downscale that works stays inside. The valid one makes 32 by 32 pixels of U8U8U8U8_ABGR from
// 64 by 64, with strides of 256 and 128 bytes, no offsets, no sync object and no notification. Each case changes some
// of its arguments and prints the result. A call that works is followed by sceGxmTransferFinish(), and its result is
// printed when it's an error.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define MIB 0x100000
#define BLOCK_SIZE (16 * MIB)
#define SRC_OFFSET (2 * MIB)
#define DST_OFFSET (8 * MIB)
#define U8U8U8U8 SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR

struct downscale_args {
    SceGxmTransferFormat src_format;
    char *src;
    unsigned int src_x, src_y;
    unsigned int width, height;
    int src_stride;
    SceGxmTransferFormat dst_format;
    char *dst;
    unsigned int dst_x, dst_y;
    int dst_stride;
    const SceGxmNotification *notification;
};

static char *mapped;

static void display_callback(const void *data) {
    (void)data;
}

static struct downscale_args valid(void) {
    const struct downscale_args args = {
        .src_format = U8U8U8U8,
        .src = mapped + SRC_OFFSET,
        .width = 64,
        .height = 64,
        .src_stride = 256,
        .dst_format = U8U8U8U8,
        .dst = mapped + DST_OFFSET,
        .dst_stride = 128,
    };
    return args;
}

static int downscale(const struct downscale_args *a, const char *name) {
    const int result = sceGxmTransferDownscale(a->src_format, a->src, a->src_x, a->src_y, a->width, a->height,
                                               a->src_stride, a->dst_format, a->dst, a->dst_x, a->dst_y, a->dst_stride,
                                               NULL, 0, a->notification);
    PRINT(name, result);
    if (result >= 0) {
        const int finish = sceGxmTransferFinish();
        if (finish < 0)
            PRINTF(finish, "%s: finish", name);
    }
    return result;
}

static void sizes(void) {
    // The width has a rule of its own from 16 on
    static const unsigned int cases[][2] = {
        { 64, 64 }, { 0, 2 },    { 1, 2 },    { 2, 2 },    { 3, 2 },  { 4, 2 },  { 14, 2 }, { 15, 2 },
        { 16, 2 },  { 18, 2 },   { 24, 2 },   { 32, 2 },   { 48, 2 }, { 50, 2 }, { 96, 2 }, { 1008, 2 },
        { 1016, 2 }, { 1024, 2 }, { 1026, 2 }, { 1040, 2 }, { 16, 0 }, { 16, 1 }, { 16, 3 }, { 16, 6 },
        { 16, 1022 }, { 16, 1024 }, { 16, 1026 }, { 1024, 1024 },
    };
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        struct downscale_args a = valid();
        a.width = cases[i][0];
        a.height = cases[i][1];
        a.src_stride = 4096;
        a.dst_stride = 2048;
        char name[32];
        sceClibSnprintf(name, sizeof(name), "%ux%u", a.width, a.height);
        downscale(&a, name);
    }
}

static void strides(void) {
    static const int cases[] = { 258, 254, 2, 128, 0, -256, 32764, 32768, -32768, -32772 };
    for (unsigned int i = 0; i < 2 * sizeof(cases) / sizeof(cases[0]); i++) {
        const int stride = cases[i % (sizeof(cases) / sizeof(cases[0]))];
        const int source = i < sizeof(cases) / sizeof(cases[0]);
        struct downscale_args a = valid();
        a.height = 4;
        if (source)
            a.src_stride = stride;
        else
            a.dst_stride = stride;
        char name[48];
        sceClibSnprintf(name, sizeof(name), "a %s stride of %d", source ? "source" : "destination", stride);
        downscale(&a, name);
    }
}

static void offsets(void) {
    static const struct {
        const char *name;
        unsigned int width, height;
        unsigned int src_x, src_y, dst_x, dst_y;
    } cases[] = {
        { "2x2 at srcX 1", 2, 2, 1, 0, 0, 0 },          { "2x2 at srcY 1", 2, 2, 0, 1, 0, 0 },
        { "2x2 at srcX 8189", 2, 2, 8189, 0, 0, 0 },    { "2x2 at srcX 8190", 2, 2, 8190, 0, 0, 0 },
        { "2x2 at srcY 8189", 2, 2, 0, 8189, 0, 0 },    { "2x2 at srcY 8190", 2, 2, 0, 8190, 0, 0 },
        { "2x2 at dstX 8190", 2, 2, 0, 0, 8190, 0 },    { "2x2 at dstX 8191", 2, 2, 0, 0, 8191, 0 },
        { "2x2 at dstY 8190", 2, 2, 0, 0, 0, 8190 },    { "2x2 at dstY 8191", 2, 2, 0, 0, 0, 8191 },
        { "1024x2 at srcX 7167", 1024, 2, 7167, 0, 0, 0 }, { "1024x2 at srcX 7168", 1024, 2, 7168, 0, 0, 0 },
        { "1024x2 at dstX 7679", 1024, 2, 0, 0, 7679, 0 }, { "1024x2 at dstX 7680", 1024, 2, 0, 0, 7680, 0 },
    };
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        struct downscale_args a = valid();
        a.width = cases[i].width;
        a.height = cases[i].height;
        a.src_x = cases[i].src_x;
        a.src_y = cases[i].src_y;
        a.dst_x = cases[i].dst_x;
        a.dst_y = cases[i].dst_y;
        a.src_stride = 4;
        a.dst_stride = 4;
        downscale(&a, cases[i].name);
    }
}

#define FORMAT(name) { #name, SCE_GXM_TRANSFER_FORMAT_##name }

static void formats(void) {
    static const struct {
        const char *name;
        SceGxmTransferFormat format;
    } cases[] = {
        FORMAT(U8_R),       FORMAT(U4U4U4U4_ABGR), FORMAT(U1U5U5U5_ABGR), FORMAT(U5U6U5_BGR),
        FORMAT(U8U8_GR),    FORMAT(U8U8U8_BGR),    FORMAT(U2U10U10U10_ABGR), FORMAT(YUYV422),
        FORMAT(RAW16),      FORMAT(RAW32),         FORMAT(RAW64),         FORMAT(RAW128),
        { "format 11", 11 << 16 },
    };
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char name[48];
        struct downscale_args a = valid();
        a.src_format = cases[i].format;
        a.src_stride = 64 * 48;
        sceClibSnprintf(name, sizeof(name), "from %s", cases[i].name);
        downscale(&a, name);
        a = valid();
        a.dst_format = cases[i].format;
        a.dst_stride = 64 * 48;
        sceClibSnprintf(name, sizeof(name), "to %s", cases[i].name);
        downscale(&a, name);
    }
}

static void two_bad_arguments(void) {
    struct downscale_args a = valid();
    a.src += 2;
    downscale(&a, "source + 2");
    a.src_stride = 258;
    downscale(&a, "source + 2 and a source stride of 258");
    a = valid();
    a.dst += 2;
    downscale(&a, "destination + 2");
    a.src_stride = 258;
    downscale(&a, "destination + 2 and a source stride of 258");
    a.src_stride = 256;
    a.src_x = 8191;
    downscale(&a, "destination + 2 and srcX 8191");
}

static void notifications(void) {
    struct downscale_args a = valid();
    SceGxmNotification notification = { .address = sceGxmGetNotificationRegion(), .value = 7 };
    a.notification = &notification;
    *notification.address = 0;
    // Only a downscale that works writes it
    if (downscale(&a, "a notification in the notification region") >= 0) {
        PRINT("wait for it", sceGxmNotificationWait(&notification));
        PRINT("its value", *notification.address);
    }
    // Any other mapped memory
    notification.address = (volatile unsigned int *)mapped;
    downscale(&a, "a notification in other memory");
}

static void no_addresses(void) {
    struct downscale_args a = valid();
    a.src = NULL;
    downscale(&a, "no source");
    a.width = 18;
    downscale(&a, "no source and a width of 18");
    a = valid();
    a.dst = NULL;
    downscale(&a, "no destination");
    a.src_format = SCE_GXM_TRANSFER_FORMAT_RAW32;
    downscale(&a, "no destination and from RAW32");
    a.src_format = U8U8U8U8;
    a.dst_format = SCE_GXM_TRANSFER_FORMAT_RAW32;
    downscale(&a, "no destination and to RAW32");
}

int main(void) {
    SceGxmInitializeParams init = { 0 };
    init.displayQueueMaxPendingCount = 2;
    init.displayQueueCallback = display_callback;
    init.displayQueueCallbackDataSize = 4;
    init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    int error = sceGxmInitialize(&init);
    if (error < 0) {
        PRINT("initialize libgxm", error);
        test_exit();
    }
    const SceUID block = sceKernelAllocMemBlock("downscale", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, BLOCK_SIZE, NULL);
    error = block;
    if (error >= 0)
        error = sceKernelGetMemBlockBase(block, (void **)&mapped);
    if (error >= 0)
        error = sceGxmMapMemory(mapped, BLOCK_SIZE, SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE);
    if (error < 0) {
        PRINT("map the images", error);
        test_exit();
    }

    sizes();
    strides();
    offsets();
    formats();
    two_bad_arguments();
    notifications();
    no_addresses();

    sceGxmTransferFinish();
    PRINT("unmap the images", sceGxmUnmapMemory(mapped));
    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
