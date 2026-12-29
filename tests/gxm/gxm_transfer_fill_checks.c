// Which error sceGxmTransferFill gives for each kind of bad argument, and for a call with two of them.
//
// The memory is one 16 MiB USER_CDRAM_RW block that is mapped for reads and writes. The destination is 8 MiB into it,
// so a fill that works stays inside. The valid fill writes 64 by 64 pixels of U8U8U8U8_ABGR with a stride of 256 bytes,
// no offsets, no sync object and no notification. Each case changes some of its arguments and prints the result. A fill
// that works is followed by sceGxmTransferFinish(), and its result is printed when it's an error.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define MIB 0x100000
#define BLOCK_SIZE (16 * MIB)
#define DST_OFFSET (8 * MIB)

struct fill_args {
    SceGxmTransferFormat format;
    char *dst;
    unsigned int x, y;
    unsigned int width, height;
    int stride;
    const SceGxmNotification *notification;
};

static char *mapped;

static void display_callback(const void *data) {
    (void)data;
}

static struct fill_args valid(void) {
    const struct fill_args args = {
        .format = SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR,
        .dst = mapped + DST_OFFSET,
        .width = 64,
        .height = 64,
        .stride = 256,
    };
    return args;
}

static int fill(const struct fill_args *a, const char *name) {
    const int result = sceGxmTransferFill(0, a->format, a->dst, a->x, a->y, a->width, a->height, a->stride, NULL, 0,
                                          a->notification);
    PRINT(name, result);
    if (result >= 0) {
        const int finish = sceGxmTransferFinish();
        if (finish < 0)
            PRINTF(finish, "%s: finish", name);
    }
    return result;
}

static void sizes(void) {
    static const unsigned int cases[][2] = { { 64, 64 },  { 0, 64 },   { 64, 0 },      { 1, 1 },     { 1024, 1 },
                                             { 1025, 1 }, { 1, 1024 }, { 1024, 1024 }, { 1, 1025 } };
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        struct fill_args a = valid();
        a.width = cases[i][0];
        a.height = cases[i][1];
        a.stride = 4096;
        char name[32];
        sceClibSnprintf(name, sizeof(name), "%ux%u", a.width, a.height);
        fill(&a, name);
    }
}

static void strides(void) {
    static const int cases[] = { 258, 254, 2, 128, 0, -256, 32764, 32768, -32768, -32772 };
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        struct fill_args a = valid();
        a.height = 2;
        a.stride = cases[i];
        char name[32];
        sceClibSnprintf(name, sizeof(name), "a stride of %d", a.stride);
        fill(&a, name);
    }
    struct fill_args a = valid();
    a.format = SCE_GXM_TRANSFER_FORMAT_U5U6U5_BGR;
    a.stride = 130;
    fill(&a, "U5U6U5_BGR with a stride of 130");
    a.stride = 129;
    fill(&a, "U5U6U5_BGR with a stride of 129");
    a.format = SCE_GXM_TRANSFER_FORMAT_U8U8U8_BGR;
    a.stride = 192;
    fill(&a, "U8U8U8_BGR with a stride of 192");
    a.stride = 196;
    fill(&a, "U8U8U8_BGR with a stride of 196");
    a.format = SCE_GXM_TRANSFER_FORMAT_YUYV422;
    a.stride = 128;
    fill(&a, "YUYV422 with a stride of 128");
    a.stride = 130;
    fill(&a, "YUYV422 with a stride of 130");
}

static void offsets(void) {
    // x, y, width, height
    static const unsigned int cases[][4] = {
        { 8190, 0, 1, 1 },    { 8191, 0, 1, 1 },    { 8192, 0, 1, 1 },    { 0, 8190, 1, 1 },    { 0, 8191, 1, 1 },
        { 7167, 0, 1024, 1 }, { 7168, 0, 1024, 1 }, { 0, 7167, 1, 1024 }, { 0, 7168, 1, 1024 },
    };
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        struct fill_args a = valid();
        a.x = cases[i][0];
        a.y = cases[i][1];
        a.width = cases[i][2];
        a.height = cases[i][3];
        a.stride = 4;
        char name[48];
        sceClibSnprintf(name, sizeof(name), "%ux%u at (%u, %u)", a.width, a.height, a.x, a.y);
        fill(&a, name);
    }
}

#define FORMAT(name) { #name, SCE_GXM_TRANSFER_FORMAT_##name }

static void formats(void) {
    static const struct {
        const char *name;
        SceGxmTransferFormat format;
    } cases[] = {
        FORMAT(U8_R),       FORMAT(U4U4U4U4_ABGR), FORMAT(U1U5U5U5_ABGR), FORMAT(U5U6U5_BGR),
        FORMAT(U8U8_GR),    FORMAT(U8U8U8_BGR),    FORMAT(U8U8U8U8_ABGR), FORMAT(U2U10U10U10_ABGR),
        FORMAT(VYUY422),    FORMAT(YVYU422),       FORMAT(UYVY422),       FORMAT(YUYV422),
        FORMAT(RAW16),      FORMAT(RAW32),         FORMAT(RAW64),         FORMAT(RAW128),
        { "format 11", 11 << 16 }, { "format 12", 12 << 16 }, { "format 14", 14 << 16 }, { "format 16", 16 << 16 },
    };
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        struct fill_args a = valid();
        a.format = cases[i].format;
        a.stride = 64 * 48;
        fill(&a, cases[i].name);
        // Each format has its own alignment of the address
        for (int offset = 1; offset <= 4; offset *= 2) {
            a.dst = mapped + DST_OFFSET + offset;
            char name[48];
            sceClibSnprintf(name, sizeof(name), "%s, address + %d", cases[i].name, offset);
            fill(&a, name);
        }
    }
    struct fill_args a = valid();
    a.format = SCE_GXM_TRANSFER_FORMAT_YUYV422;
    a.width = 63;
    fill(&a, "YUYV422 with a width of 63");
    a.width = 62;
    fill(&a, "YUYV422 with a width of 62");
    a.x = 1;
    fill(&a, "YUYV422 with a width of 62 at x 1");
    a.x = 2;
    fill(&a, "YUYV422 with a width of 62 at x 2");
    a.y = 1;
    a.height = 63;
    fill(&a, "YUYV422 with a height of 63 at y 1");
}

static void two_bad_arguments(void) {
    struct fill_args a = valid();
    a.dst = mapped + DST_OFFSET + 2;
    a.format = SCE_GXM_TRANSFER_FORMAT_RAW32;
    fill(&a, "RAW32 and address + 2");
    a.format = 11 << 16;
    fill(&a, "format 11 and address + 2");
    a = valid();
    a.dst = mapped + DST_OFFSET + 2;
    a.width = 0;
    fill(&a, "address + 2 and a width of 0");
    a.width = 64;
    a.stride = 258;
    fill(&a, "address + 2 and a stride of 258");
}

static void notifications(void) {
    struct fill_args a = valid();
    SceGxmNotification notification = { .address = sceGxmGetNotificationRegion(), .value = 7 };
    a.notification = &notification;
    *notification.address = 0;
    // Only a fill that works writes it
    if (fill(&a, "a notification in the notification region") >= 0) {
        PRINT("wait for it", sceGxmNotificationWait(&notification));
        PRINT("its value", *notification.address);
    }
    // Any other mapped memory
    notification.address = (volatile unsigned int *)mapped;
    fill(&a, "a notification in other memory");
}

static void no_address(void) {
    struct fill_args a = valid();
    a.dst = NULL;
    fill(&a, "no address");
    a.width = 0;
    fill(&a, "no address and a width of 0");
    a = valid();
    a.dst = NULL;
    a.format = SCE_GXM_TRANSFER_FORMAT_RAW32;
    fill(&a, "no address and RAW32");
    a.format = 11 << 16;
    fill(&a, "no address and format 11");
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
    const SceUID block = sceKernelAllocMemBlock("fill", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, BLOCK_SIZE, NULL);
    error = block;
    if (error >= 0)
        error = sceKernelGetMemBlockBase(block, (void **)&mapped);
    if (error >= 0)
        error = sceGxmMapMemory(mapped, BLOCK_SIZE, SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE);
    if (error < 0) {
        PRINT("map the destination", error);
        test_exit();
    }

    sizes();
    strides();
    offsets();
    formats();
    two_bad_arguments();
    notifications();
    no_address();

    sceGxmTransferFinish();
    PRINT("unmap the destination", sceGxmUnmapMemory(mapped));
    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
