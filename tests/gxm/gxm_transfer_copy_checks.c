// Which error sceGxmTransferCopy gives for each kind of bad argument, and for a call with two bad
// arguments whose checks give different errors, which error it gives. The memory is one 16 MiB
// USER_CDRAM_RW block mapped with READ and WRITE and zeroed by the CPU. The source is 2 MiB into it
// and the destination 8 MiB into it, so a call that works stays inside the block. The valid copy
// is 64 by 64 pixels of U8U8U8U8_ABGR, linear to linear, with strides of 256 bytes, no offsets, no
// color key, no sync object, no sync flags and no notification. Each case changes the valid copy
// as it says and prints the result. A call that works is followed by sceGxmTransferFinish(), whose
// result it prints too. The cases:
// - the valid copy
// - a width of 0, a height of 0, and both 0, with the strides of the valid copy
// - widths of 1024, 1025, 2048 and 4096 with a height of 1 and strides of 4 times the width
// - heights of 1024, 1025 and 2048 with a width of 1 and strides of 4
// - 1024x1024 and 1024x1025 with strides of 4096, RAW64 1024x512 and 1024x513 with strides of
//   8192, RAW128 512x512 and 512x513 with strides of 8192, RAW64 512x1024 and RAW128 256x1024 with
//   strides of 4096, and RAW128 1024x1 with strides of 16384
// - 1 by 1 copies with strides of 4 and srcX, srcY, dstX or dstY of 8190, 8191 and 8192, 1024
//   wide copies with srcX or dstX of 7167 and 7168, and 1024 high copies with a width of 1,
//   strides of 4 and srcY of 7167 and 7168
// - source strides of 258 (4 times the width plus 2), 254, 2, 128 (below the width), 0, -256,
//   32764, 32768, -32768 and -32772, the last seven with a height of 2, and destination strides of
//   258, 128 and 0. Then 64x2 copies of RAW16 with source strides of 128 and 130, and of U8_R with
//   source strides of 64 and 65. Their destination strides are 64 times the pixel size.
// - layouts: swizzled to swizzled, tiled to swizzled, swizzled to tiled, tiled to tiled, linear to
//   swizzled of 48x64, 64x48, 96x64, 8x8 and 1024x1, linear to tiled of 48x64, linear to tiled with
//   dstX 32, linear to swizzled with dstY 64, and tiled to linear with srcX 32. A tiled or swizzled
//   image has a stride of 4 times its width.
// - formats: RAW32 to RAW64 and RAW64 to RAW32, RAW32, RAW16, RAW64 and RAW128 to themselves,
//   RAW32 with a tiled destination, a tiled source and a swizzled destination, RAW64 with a tiled
//   destination and a swizzled destination, U8U8U8U8_ABGR to RAW32 and RAW32 to U8U8U8U8_ABGR,
//   U8U8U8U8_ABGR to YUYV422, YUYV422 to U8U8U8U8_ABGR, YUYV422 to UYVY422 with strides of 128, the
//   same with a width of 63, with srcX 1, with srcX 1 and a width of 63, and with srcX 2 and a width
//   of 62
// - source formats 0x000B0000, 0x000C0000, 0x000E0000, 0x00100000, 0x00140000 and 0x00060001,
//   destination formats 0x000B0000 and 0x00140000, and source and destination types 0x00C00000 and
//   0x01000000
// - color keys: pass with the valid copy, with a tiled destination, a swizzled source and RAW32,
//   and a mode of 3. Pass uses a key of 0 and a mask of 0xFFFFFFFF.
// - two bad arguments whose checks give different errors: a width of 0 and linear to swizzled with
//   a height of 48, a width of 1025 and RAW32 to RAW64, a stride of 258 and swizzled to swizzled,
//   swizzled to swizzled and 48x64, a color key with a tiled destination of 48x64, RAW32 to RAW64
//   and a stride of 258, and tiled to swizzled and source format 0x000B0000
// - sync flags with no sync object: fragment, vertex and both, a notification in the notification
//   region with no flags, then flags of 0x4 and 0xFFFFFFFF. The notification case waits for the
//   notification when the copy works and prints the wait result and the notification value.
// Then last the NULL pointers: a NULL source with a width of 0, with RAW32 to RAW64, with source
// format 0x000B0000, with a 1 by 1 copy at srcX 8191 and strides of 4, and with a tiled
// destination of 48x64, then a NULL source alone and a NULL destination alone.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define MIB 0x100000

#define RW (SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE)
#define BLOCK_SIZE (16 * MIB)
#define SRC_OFFSET (2 * MIB)
#define DST_OFFSET (8 * MIB)
#define U8U8U8U8 SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR
#define RAW16 SCE_GXM_TRANSFER_FORMAT_RAW16
#define RAW32 SCE_GXM_TRANSFER_FORMAT_RAW32
#define RAW64 SCE_GXM_TRANSFER_FORMAT_RAW64
#define RAW128 SCE_GXM_TRANSFER_FORMAT_RAW128
#define LINEAR SCE_GXM_TRANSFER_LINEAR
#define TILED SCE_GXM_TRANSFER_TILED
#define SWIZZLED SCE_GXM_TRANSFER_SWIZZLED
// A value between two transfer formats that names no format
#define NO_FORMAT ((SceGxmTransferFormat)0x000B0000)

struct copy_args {
    unsigned int width, height;
    unsigned int key_value, key_mask;
    SceGxmTransferColorKeyMode key_mode;
    SceGxmTransferFormat src_format;
    SceGxmTransferType src_type;
    const void *src;
    unsigned int src_x, src_y;
    int src_stride;
    SceGxmTransferFormat dst_format;
    SceGxmTransferType dst_type;
    void *dst;
    unsigned int dst_x, dst_y;
    int dst_stride;
    unsigned int sync_flags;
    const SceGxmNotification *notification;
};

static char *mapped;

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

static struct copy_args valid(void) {
    struct copy_args a = { 0 };
    a.width = 64;
    a.height = 64;
    a.key_mode = SCE_GXM_TRANSFER_COLORKEY_NONE;
    a.src_format = U8U8U8U8;
    a.src_type = LINEAR;
    a.src = mapped + SRC_OFFSET;
    a.src_stride = 256;
    a.dst_format = U8U8U8U8;
    a.dst_type = LINEAR;
    a.dst = mapped + DST_OFFSET;
    a.dst_stride = 256;
    return a;
}

static int copy(const char *what, const struct copy_args *a) {
    const int result = sceGxmTransferCopy(a->width, a->height, a->key_value, a->key_mask, a->key_mode,
                                          a->src_format, a->src_type, a->src, a->src_x, a->src_y, a->src_stride,
                                          a->dst_format, a->dst_type, a->dst, a->dst_x, a->dst_y, a->dst_stride,
                                          NULL, a->sync_flags, a->notification);
    PRINT(what, result);
    if (result >= 0)
        PRINTF(sceGxmTransferFinish(), "%s: finish", what);
    return result;
}

// A copy of width by height pixels with strides of 4 times the width
static void sized(const char *what, unsigned int width, unsigned int height) {
    struct copy_args a = valid();
    a.width = width;
    a.height = height;
    a.src_stride = (int)(width * 4);
    a.dst_stride = (int)(width * 4);
    copy(what, &a);
}

// A copy of format at bytes per pixel, width by height pixels with strides of width times bytes
static void raw(const char *what, SceGxmTransferFormat src_format, unsigned int src_bytes,
                SceGxmTransferFormat dst_format, unsigned int dst_bytes, unsigned int width, unsigned int height) {
    struct copy_args a = valid();
    a.width = width;
    a.height = height;
    a.src_format = src_format;
    a.src_stride = (int)(width * src_bytes);
    a.dst_format = dst_format;
    a.dst_stride = (int)(width * dst_bytes);
    copy(what, &a);
}

// A 1 by 1 copy with strides of 4 and the offsets
static void offset(const char *what, unsigned int src_x, unsigned int src_y, unsigned int dst_x, unsigned int dst_y) {
    struct copy_args a = valid();
    a.width = 1;
    a.height = 1;
    a.src_stride = 4;
    a.dst_stride = 4;
    a.src_x = src_x;
    a.src_y = src_y;
    a.dst_x = dst_x;
    a.dst_y = dst_y;
    copy(what, &a);
}

// A 1024 by 1 copy with strides of 4096 and the x offsets
static void wide_offset(const char *what, unsigned int src_x, unsigned int dst_x) {
    struct copy_args a = valid();
    a.width = 1024;
    a.height = 1;
    a.src_stride = 4096;
    a.dst_stride = 4096;
    a.src_x = src_x;
    a.dst_x = dst_x;
    copy(what, &a);
}

static void src_stride(const char *what, int stride, unsigned int height) {
    struct copy_args a = valid();
    a.height = height;
    a.src_stride = stride;
    copy(what, &a);
}

static void dst_stride(const char *what, int stride) {
    struct copy_args a = valid();
    a.dst_stride = stride;
    copy(what, &a);
}

// A copy between the layouts of width by height pixels with strides of 4 times the width
static void layout(const char *what, SceGxmTransferType src_type, SceGxmTransferType dst_type, unsigned int width,
                   unsigned int height) {
    struct copy_args a = valid();
    a.width = width;
    a.height = height;
    a.src_type = src_type;
    a.src_stride = (int)(width * 4);
    a.dst_type = dst_type;
    a.dst_stride = (int)(width * 4);
    copy(what, &a);
}

static void sizes(void) {
    struct copy_args a = valid();
    copy("the valid copy", &a);
    a.width = 0;
    copy("a width of 0", &a);
    a = valid();
    a.height = 0;
    copy("a height of 0", &a);
    a.width = 0;
    copy("a width and height of 0", &a);
    sized("1024x1", 1024, 1);
    sized("1025x1", 1025, 1);
    sized("2048x1", 2048, 1);
    sized("4096x1", 4096, 1);
    sized("1x1024", 1, 1024);
    sized("1x1025", 1, 1025);
    sized("1x2048", 1, 2048);
    sized("1024x1024", 1024, 1024);
    sized("1024x1025", 1024, 1025);
    raw("RAW64 1024x512", RAW64, 8, RAW64, 8, 1024, 512);
    raw("RAW64 1024x513", RAW64, 8, RAW64, 8, 1024, 513);
    raw("RAW128 512x512", RAW128, 16, RAW128, 16, 512, 512);
    raw("RAW128 512x513", RAW128, 16, RAW128, 16, 512, 513);
    raw("RAW64 512x1024", RAW64, 8, RAW64, 8, 512, 1024);
    raw("RAW128 256x1024", RAW128, 16, RAW128, 16, 256, 1024);
    raw("RAW128 1024x1", RAW128, 16, RAW128, 16, 1024, 1);
}

static void offsets(void) {
    offset("srcX 8190", 8190, 0, 0, 0);
    offset("srcX 8191", 8191, 0, 0, 0);
    offset("srcX 8192", 8192, 0, 0, 0);
    offset("srcY 8190", 0, 8190, 0, 0);
    offset("srcY 8191", 0, 8191, 0, 0);
    offset("srcY 8192", 0, 8192, 0, 0);
    offset("dstX 8190", 0, 0, 8190, 0);
    offset("dstX 8191", 0, 0, 8191, 0);
    offset("dstX 8192", 0, 0, 8192, 0);
    offset("dstY 8190", 0, 0, 0, 8190);
    offset("dstY 8191", 0, 0, 0, 8191);
    offset("dstY 8192", 0, 0, 0, 8192);
    wide_offset("1024 wide at srcX 7167", 7167, 0);
    wide_offset("1024 wide at srcX 7168", 7168, 0);
    wide_offset("1024 wide at dstX 7167", 0, 7167);
    wide_offset("1024 wide at dstX 7168", 0, 7168);
    struct copy_args a = valid();
    a.width = 1;
    a.height = 1024;
    a.src_stride = 4;
    a.dst_stride = 4;
    a.src_y = 7167;
    copy("1024 high at srcY 7167", &a);
    a.src_y = 7168;
    copy("1024 high at srcY 7168", &a);
}

static void strides(void) {
    src_stride("a source stride of 258", 258, 64);
    src_stride("a source stride of 254", 254, 64);
    src_stride("a source stride of 2", 2, 64);
    src_stride("a source stride of 128", 128, 2);
    src_stride("a source stride of 0", 0, 2);
    src_stride("a source stride of -256", -256, 2);
    src_stride("a source stride of 32764", 32764, 2);
    src_stride("a source stride of 32768", 32768, 2);
    src_stride("a source stride of -32768", -32768, 2);
    src_stride("a source stride of -32772", -32772, 2);
    dst_stride("a destination stride of 258", 258);
    dst_stride("a destination stride of 128", 128);
    dst_stride("a destination stride of 0", 0);
    struct copy_args a = valid();
    a.height = 2;
    a.src_format = RAW16;
    a.dst_format = RAW16;
    a.dst_stride = 128;
    a.src_stride = 128;
    copy("RAW16 with a source stride of 128", &a);
    a.src_stride = 130;
    copy("RAW16 with a source stride of 130", &a);
    a.src_format = SCE_GXM_TRANSFER_FORMAT_U8_R;
    a.dst_format = SCE_GXM_TRANSFER_FORMAT_U8_R;
    a.dst_stride = 64;
    a.src_stride = 64;
    copy("U8_R with a source stride of 64", &a);
    a.src_stride = 65;
    copy("U8_R with a source stride of 65", &a);
}

static void layouts(void) {
    layout("swizzled to swizzled", SWIZZLED, SWIZZLED, 64, 64);
    layout("tiled to swizzled", TILED, SWIZZLED, 64, 64);
    layout("swizzled to tiled", SWIZZLED, TILED, 64, 64);
    layout("tiled to tiled", TILED, TILED, 64, 64);
    layout("linear to swizzled 48x64", LINEAR, SWIZZLED, 48, 64);
    layout("linear to swizzled 64x48", LINEAR, SWIZZLED, 64, 48);
    layout("linear to swizzled 96x64", LINEAR, SWIZZLED, 96, 64);
    layout("linear to swizzled 8x8", LINEAR, SWIZZLED, 8, 8);
    layout("linear to swizzled 1024x1", LINEAR, SWIZZLED, 1024, 1);
    layout("linear to tiled 48x64", LINEAR, TILED, 48, 64);
    struct copy_args a = valid();
    a.dst_type = TILED;
    a.dst_x = 32;
    copy("linear to tiled with dstX 32", &a);
    a = valid();
    a.dst_type = SWIZZLED;
    a.dst_y = 64;
    copy("linear to swizzled with dstY 64", &a);
    a = valid();
    a.src_type = TILED;
    a.src_x = 32;
    copy("tiled to linear with srcX 32", &a);
}

static void formats(void) {
    raw("RAW32 to RAW64", RAW32, 4, RAW64, 8, 64, 64);
    raw("RAW64 to RAW32", RAW64, 8, RAW32, 4, 64, 64);
    raw("RAW32 to RAW32", RAW32, 4, RAW32, 4, 64, 64);
    raw("RAW16 to RAW16", RAW16, 2, RAW16, 2, 64, 64);
    raw("RAW64 to RAW64", RAW64, 8, RAW64, 8, 64, 64);
    raw("RAW128 to RAW128", RAW128, 16, RAW128, 16, 64, 64);
    struct copy_args a = valid();
    a.src_format = RAW32;
    a.dst_format = RAW32;
    a.dst_type = TILED;
    copy("RAW32 with a tiled destination", &a);
    a.dst_type = LINEAR;
    a.src_type = TILED;
    copy("RAW32 with a tiled source", &a);
    a.src_type = LINEAR;
    a.dst_type = SWIZZLED;
    copy("RAW32 with a swizzled destination", &a);
    a = valid();
    a.src_format = RAW64;
    a.src_stride = 512;
    a.dst_format = RAW64;
    a.dst_stride = 512;
    a.dst_type = TILED;
    copy("RAW64 with a tiled destination", &a);
    a.dst_type = SWIZZLED;
    copy("RAW64 with a swizzled destination", &a);
    raw("U8U8U8U8 to RAW32", U8U8U8U8, 4, RAW32, 4, 64, 64);
    raw("RAW32 to U8U8U8U8", RAW32, 4, U8U8U8U8, 4, 64, 64);
    raw("U8U8U8U8 to YUYV422", U8U8U8U8, 4, SCE_GXM_TRANSFER_FORMAT_YUYV422, 2, 64, 64);
    raw("YUYV422 to U8U8U8U8", SCE_GXM_TRANSFER_FORMAT_YUYV422, 2, U8U8U8U8, 4, 64, 64);
    raw("YUYV422 to UYVY422", SCE_GXM_TRANSFER_FORMAT_YUYV422, 2, SCE_GXM_TRANSFER_FORMAT_UYVY422, 2, 64, 64);
    a = valid();
    a.width = 63;
    a.src_format = SCE_GXM_TRANSFER_FORMAT_YUYV422;
    a.src_stride = 128;
    a.dst_format = SCE_GXM_TRANSFER_FORMAT_UYVY422;
    a.dst_stride = 128;
    copy("YUYV422 to UYVY422 with a width of 63", &a);
    a.width = 64;
    a.src_x = 1;
    copy("YUYV422 to UYVY422 with srcX 1", &a);
    a.width = 63;
    copy("YUYV422 to UYVY422 with srcX 1 and a width of 63", &a);
    a.width = 62;
    a.src_x = 2;
    copy("YUYV422 to UYVY422 with srcX 2 and a width of 62", &a);
}

static void bad_values(void) {
    struct copy_args a = valid();
    a.src_format = NO_FORMAT;
    copy("source format 0x000B0000", &a);
    a.src_format = (SceGxmTransferFormat)0x000C0000;
    copy("source format 0x000C0000", &a);
    a.src_format = (SceGxmTransferFormat)0x000E0000;
    copy("source format 0x000E0000", &a);
    a.src_format = (SceGxmTransferFormat)0x00100000;
    copy("source format 0x00100000", &a);
    a.src_format = (SceGxmTransferFormat)0x00140000;
    copy("source format 0x00140000", &a);
    a.src_format = (SceGxmTransferFormat)0x00060001;
    copy("source format 0x00060001", &a);
    a = valid();
    a.dst_format = NO_FORMAT;
    copy("destination format 0x000B0000", &a);
    a.dst_format = (SceGxmTransferFormat)0x00140000;
    copy("destination format 0x00140000", &a);
    a = valid();
    a.src_type = (SceGxmTransferType)0x00C00000;
    copy("source type 0x00C00000", &a);
    a.src_type = (SceGxmTransferType)0x01000000;
    copy("source type 0x01000000", &a);
    a = valid();
    a.dst_type = (SceGxmTransferType)0x00C00000;
    copy("destination type 0x00C00000", &a);
    a.dst_type = (SceGxmTransferType)0x01000000;
    copy("destination type 0x01000000", &a);
}

static void color_keys(void) {
    struct copy_args a = valid();
    a.key_mode = SCE_GXM_TRANSFER_COLORKEY_PASS;
    a.key_mask = 0xFFFFFFFF;
    copy("color key pass", &a);
    a.dst_type = TILED;
    copy("color key pass with a tiled destination", &a);
    a.dst_type = LINEAR;
    a.src_type = SWIZZLED;
    copy("color key pass with a swizzled source", &a);
    a.src_type = LINEAR;
    a.src_format = RAW32;
    a.dst_format = RAW32;
    copy("color key pass with RAW32", &a);
    a = valid();
    a.key_mode = (SceGxmTransferColorKeyMode)3;
    copy("a color key mode of 3", &a);
}

static void sync_flags(void) {
    struct copy_args a = valid();
    a.sync_flags = SCE_GXM_TRANSFER_FRAGMENT_SYNC;
    copy("fragment sync with no sync object", &a);
    a.sync_flags = SCE_GXM_TRANSFER_VERTEX_SYNC;
    copy("vertex sync with no sync object", &a);
    a.sync_flags = SCE_GXM_TRANSFER_FRAGMENT_SYNC | SCE_GXM_TRANSFER_VERTEX_SYNC;
    copy("both syncs with no sync object", &a);

    volatile unsigned int *region = sceGxmGetNotificationRegion();
    region[0] = 0;
    SceGxmNotification notification = { .address = region, .value = 7 };
    a = valid();
    a.notification = &notification;
    // Waits only after a copy that works, since a refused one never writes the notification
    if (copy("a notification in the notification region", &a) >= 0) {
        PRINT("wait for the notification", sceGxmNotificationWait(&notification));
        PRINT("the notification value after the wait", region[0]);
    }

    // Flags that name no sync go last but for the NULL pointers, in case they make the copy wait
    a = valid();
    a.sync_flags = 0x4;
    copy("sync flags 0x4", &a);
    a.sync_flags = 0xFFFFFFFF;
    copy("sync flags 0xFFFFFFFF", &a);
}

static void two_bad(void) {
    struct copy_args a = valid();
    a.width = 0;
    a.height = 48;
    a.dst_type = SWIZZLED;
    copy("a width of 0 and linear to swizzled with a height of 48", &a);
    a = valid();
    a.width = 1025;
    a.src_format = RAW32;
    a.src_stride = 4100;
    a.dst_format = RAW64;
    a.dst_stride = 8200;
    copy("a width of 1025 and RAW32 to RAW64", &a);
    a = valid();
    a.src_type = SWIZZLED;
    a.dst_type = SWIZZLED;
    a.src_stride = 258;
    copy("a stride of 258 and swizzled to swizzled", &a);
    layout("swizzled to swizzled 48x64", SWIZZLED, SWIZZLED, 48, 64);
    a = valid();
    a.width = 48;
    a.src_stride = 192;
    a.dst_stride = 192;
    a.dst_type = TILED;
    a.key_mode = SCE_GXM_TRANSFER_COLORKEY_PASS;
    a.key_mask = 0xFFFFFFFF;
    copy("a color key with a tiled destination of 48x64", &a);
    a = valid();
    a.src_format = RAW32;
    a.src_stride = 258;
    a.dst_format = RAW64;
    a.dst_stride = 512;
    copy("RAW32 to RAW64 and a stride of 258", &a);
    a = valid();
    a.src_type = TILED;
    a.dst_type = SWIZZLED;
    a.src_format = NO_FORMAT;
    copy("tiled to swizzled and source format 0x000B0000", &a);
}

// The NULL source cases with a second bad argument go first, and the NULL destination, which the GPU
// would write if the copy works, goes last
static void null_pointers(void) {
    struct copy_args a = valid();
    a.src = NULL;
    a.width = 0;
    copy("a NULL source and a width of 0", &a);
    a = valid();
    a.src = NULL;
    a.src_format = RAW32;
    a.dst_format = RAW64;
    a.dst_stride = 512;
    copy("a NULL source and RAW32 to RAW64", &a);
    a = valid();
    a.src = NULL;
    a.src_format = NO_FORMAT;
    copy("a NULL source and source format 0x000B0000", &a);
    a = valid();
    a.src = NULL;
    a.width = 1;
    a.height = 1;
    a.src_stride = 4;
    a.dst_stride = 4;
    a.src_x = 8191;
    copy("a NULL source and srcX 8191", &a);
    a = valid();
    a.src = NULL;
    a.width = 48;
    a.src_stride = 192;
    a.dst_stride = 192;
    a.dst_type = TILED;
    copy("a NULL source and a tiled destination of 48x64", &a);
    a = valid();
    a.src = NULL;
    copy("a NULL source", &a);
    a = valid();
    a.dst = NULL;
    copy("a NULL destination", &a);
}

int main(void) {
    const int init = initialize();
    PRINT("initialize libgxm", init);
    if (init < 0)
        test_exit();
    const SceUID block = sceKernelAllocMemBlock("gxm transfer copy", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
                                                BLOCK_SIZE, NULL);
    PRINT("allocate the block", test_created(block));
    if (block < 0)
        test_exit();
    sceKernelGetMemBlockBase(block, (void **)&mapped);
    sceClibMemset(mapped, 0, BLOCK_SIZE);
    const int map = sceGxmMapMemory(mapped, BLOCK_SIZE, RW);
    PRINT("map the block", map);
    if (map < 0)
        test_exit();

    sizes();
    offsets();
    strides();
    layouts();
    formats();
    bad_values();
    color_keys();
    two_bad();
    sync_flags();
    // NULL pointers go last, so an implementation that crashes on them loses nothing else
    null_pointers();

    PRINT("unmap the block", sceGxmUnmapMemory(mapped));
    sceKernelFreeMemBlock(block);
    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
