// Checks the order between scenes and transfers when something orders them, and the values
// sceGxmTransferFill, sceGxmTransferDownscale and sceGxmTransferCopy write. The memory is three 16
// KiB USER_RW_UNCACHE blocks mapped for GPU reads and writes: the surface block, block A and block
// B. Each holds a linear 64x64 image of U8U8U8U8_ABGR pixels with a stride of 64 pixels, unless a
// case says otherwise. The surface block is an A8B8G8R8 color surface of a 64x64 render target with
// no depth surface, and texture B is a 64x64 U8U8U8U8_ABGR linear texture of block B with point
// filtering. Before each case the CPU writes every word of the blocks the case looks at. The old
// pattern is 0xA5000000 | i in word i, the fill word is 0x5A5A5A5A. Every case waits for
// sceGxmTransferFinish, and for sceGxmFinish when it has a scene, before it reads memory, except
// the transfer notification case, which reads when its notification wait returns. Every case reads
// all of its memory before it prints. A transfer and a scene with nothing ordering them may run at
// the same time, so no case leaves them unordered.
// The cases:
// - scene then copy: the surface holds the old pattern and A the fill word. A scene clears the
//   surface to 0xFF0000FF and ends, then sceGxmTransferCopy copies the 64x64 surface to A. The
//   order comes from sceGxmFinish between them, from a wait on the scene's fragment notification,
//   from one sync object as the scene's fragment sync object and the copy's sync object, or from
//   SCE_GXM_SCENE_FRAGMENT_TRANSFER_SYNC on the scene and SCE_GXM_TRANSFER_FRAGMENT_SYNC on the
//   copy. Prints the results of sceGxmBeginScene, sceGxmEndScene, the notification wait for that
//   case, sceGxmTransferCopy, sceGxmTransferFinish, then how many words of A hold 0xFF0000FF,
//   their old pattern, the fill word or another value, and how many words of the surface hold
//   0xFF0000FF.
// - fill then scene: B holds the old pattern and the surface 0. sceGxmTransferFill fills all of
//   B with the case's color, then a scene draws texture B over the whole surface. The order comes
//   from sceGxmTransferFinish between them, from a wait on the fill's notification, from one sync
//   object as the fill's sync object and the scene's fragment sync object, from
//   SCE_GXM_TRANSFER_FRAGMENT_SYNC on the fill and SCE_GXM_SCENE_FRAGMENT_TRANSFER_SYNC on the
//   scene, or from SCE_GXM_TRANSFER_VERTEX_SYNC on the fill and SCE_GXM_SCENE_VERTEX_TRANSFER_SYNC
//   on the scene. The color is 0xFF00FF00 plus 0x10000 times the number of the order, from 0 to 4
//   as listed here, so each case has its own. Prints the results of sceGxmTransferFill, the wait
//   for the first two orders, sceGxmBeginScene, sceGxmEndScene, sceGxmTransferFinish, then how
//   many words of the surface hold the case's color, the old pattern of their index, 0 or another
//   value, and how many words of B hold the case's color.
// - fill then copy: B holds the old pattern and A the fill word. sceGxmTransferFill fills B with
//   0xFFFF0000, then sceGxmTransferCopy copies B to A, both with one sync object, both with
//   SCE_GXM_TRANSFER_FRAGMENT_SYNC, or both with SCE_GXM_TRANSFER_VERTEX_SYNC. Prints both results,
//   the sceGxmTransferFinish result, and how many words of A hold 0xFFFF0000, their old pattern,
//   the fill word or another value.
// - fill formats: A holds 0x5A in every byte. sceGxmTransferFill writes 0x87654321 to a 4x2
//   rectangle at (2, 1) of an image with a stride of 16 pixels, in U8_R, U4U4U4U4_ABGR,
//   U1U5U5U5_ABGR, U5U6U5_BGR, U8U8_GR, U8U8U8_BGR, U8U8U8U8_ABGR and U2U10U10U10_ABGR. Prints the
//   fill and sceGxmTransferFinish results, and for a fill that succeeded how many bytes of the
//   block changed, the offset of the first one, and the bytes of pixels (2, 1) and (5, 2) read as
//   a little endian number.
// - downscale: A holds the fill word. B holds a 16x16 image with a stride of 16 pixels, made of
//   64 blocks of 2x2 pixels with the values downscale_source() gives. sceGxmTransferDownscale
//   writes it to an 8x8 image in A with a stride of 8 pixels. Prints the downscale and
//   sceGxmTransferFinish results, how many words of A changed, for each model of how four pixels
//   are combined how many of the 256 output channels match it, and the output pixels of blocks 1,
//   2, 3 and 5.
// - color key: A holds the fill word. B holds a 16x16 image with a stride of 16 pixels, where
//   pixel i holds one of four classes by i % 4: the key 0xFF00FF00, the key with alpha 0, the key
//   with red 1, and 0xFF123456. sceGxmTransferCopy copies it to A with the same stride, with key
//   value 0xFF00FF00, with key mask 0x00FFFFFF and the modes NONE, REJECT and PASS, then with key
//   mask 0xFFFFFFFF and REJECT and PASS, then with key mask 0x0000FF00 and REJECT. Prints the copy
//   and sceGxmTransferFinish results, then for a copy that succeeded how many pixels of each class
//   got the source value, how many kept the fill word, how many hold another value, and how many
//   words of A past the copied 256 pixels changed.
// - transfer notification: A holds the fill word. sceGxmTransferFill fills A with 0xFF336699,
//   sceGxmTransferCopy copies B with the old pattern to A, and sceGxmTransferDownscale writes B,
//   all 0xFF808080, to a 32x32 image in A with a stride of 64 pixels. Each sends a notification
//   with its own value, and the test waits for it with sceGxmNotificationWait. Prints the
//   transfer result, the wait result, how many pixels hold the expected value when the wait
//   returned, the notification value, and the sceGxmTransferFinish result after the reads.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define WORDS (SIZE * SIZE)
#define STRIDE_BYTES (SIZE * 4)
#define BLOCK_SIZE (16 * 1024)
#define FORMAT SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR
#define LINEAR SCE_GXM_TRANSFER_LINEAR
#define FILL_WORD 0x5A5A5A5Au
#define FILL_BYTE 0x5A
#define OLD_TAG 0xA5000000u
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u
// The fill formats case
#define FORMAT_COLOR 0x87654321u
#define FORMAT_STRIDE 16
// The downscale case: a 16x16 source of 2x2 blocks, 8 blocks a row
#define DOWNSCALE_SIZE 16
#define DOWNSCALE_BLOCKS 64
#define DOWNSCALE_MODELS 5
// The color key case
#define KEY_SIZE 16
#define KEY_VALUE 0xFF00FF00u
#define KEY_CLASSES 4
// The transfer notification case
#define NOTIFY_FILL 0xFF336699u
#define NOTIFY_GRAY 0xFF808080u

enum order { ORDER_WAIT, ORDER_NOTIFICATION, ORDER_SYNC_OBJECT, ORDER_FRAGMENT_FLAGS, ORDER_VERTEX_FLAGS };

static volatile unsigned int *surface_mem, *a_mem, *b_mem;
static volatile unsigned int *region;
static SceGxmRenderTarget *target;
static SceGxmColorSurface surface;
static SceGxmSyncObject *sync_object;
static SceGxmTexture texture;
static SceGxmFragmentProgram *texture_program;

// Maps pixels of the surface to clip space, like render_begin_surface() does
static const float surface_matrix[16] = {
    2.0f / SIZE, 0, 0, 0, 0, -2.0f / SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
};

static unsigned int old_word(int i) {
    return OLD_TAG | (unsigned int)i;
}

static void fill_old(volatile unsigned int *mem) {
    for (int i = 0; i < WORDS; i++)
        mem[i] = old_word(i);
}

static void fill_words(volatile unsigned int *mem, unsigned int word) {
    for (int i = 0; i < WORDS; i++)
        mem[i] = word;
}

// How many words of a 64x64 image hold color, their own old pattern, the base word, or another value
typedef struct counts {
    int color, old, base, other;
} counts;

static counts count_words(volatile unsigned int *mem, unsigned int color, unsigned int base) {
    counts c = { 0, 0, 0, 0 };
    for (int i = 0; i < WORDS; i++) {
        const unsigned int word = mem[i];
        if (word == color)
            c.color++;
        else if (word == old_word(i))
            c.old++;
        else if (word == base)
            c.base++;
        else
            c.other++;
    }
    return c;
}

// Begins a scene on the surface with flags and a fragment sync object, with the state render_begin_surface() sets
static int begin_scene(unsigned int flags, SceGxmSyncObject *fragment_sync) {
    const int result = sceGxmBeginScene(render_context, flags, target, NULL, NULL, fragment_sync, &surface, NULL);
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, SIZE / 2.0f, SIZE / 2.0f, SIZE / 2.0f, -(SIZE / 2.0f), 0.0f, 1.0f);
    render_set_transform(surface_matrix);
    return result;
}

static int copy_image(const volatile unsigned int *src, volatile unsigned int *dst, SceGxmSyncObject *sync,
                      unsigned int flags, const SceGxmNotification *notification) {
    return sceGxmTransferCopy(SIZE, SIZE, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE, FORMAT, LINEAR, (const void *)src, 0, 0,
                              STRIDE_BYTES, FORMAT, LINEAR, (void *)dst, 0, 0, STRIDE_BYTES, sync, flags,
                              notification);
}

static int fill_image(volatile unsigned int *dst, unsigned int color, SceGxmSyncObject *sync, unsigned int flags,
                      const SceGxmNotification *notification) {
    return sceGxmTransferFill(color, FORMAT, (void *)dst, 0, 0, SIZE, SIZE, STRIDE_BYTES, sync, flags, notification);
}

// A scene clears the surface, then a copy reads it
static void scene_then_copy(const char *name, enum order order) {
    fill_old(surface_mem);
    fill_words(a_mem, FILL_WORD);
    region[0] = 0;
    const SceGxmNotification n = { region, 1 };
    SceGxmSyncObject *sync = order == ORDER_SYNC_OBJECT ? sync_object : NULL;
    const unsigned int scene_flags = order == ORDER_FRAGMENT_FLAGS ? SCE_GXM_SCENE_FRAGMENT_TRANSFER_SYNC : 0;
    const unsigned int copy_flags = order == ORDER_FRAGMENT_FLAGS ? SCE_GXM_TRANSFER_FRAGMENT_SYNC : 0;

    const int begin = begin_scene(scene_flags, sync);
    render_clear(RED);
    const int end = sceGxmEndScene(render_context, NULL, order == ORDER_NOTIFICATION ? &n : NULL);
    int wait = 0;
    if (order == ORDER_WAIT)
        sceGxmFinish(render_context);
    else if (order == ORDER_NOTIFICATION)
        wait = begin < 0 ? begin : end < 0 ? end : sceGxmNotificationWait(&n);
    const int copy = copy_image(surface_mem, a_mem, sync, copy_flags, NULL);
    const int transfer_finish = sceGxmTransferFinish();
    sceGxmFinish(render_context);

    const counts copied = count_words(a_mem, RED, FILL_WORD);
    const int drawn = count_words(surface_mem, RED, 0).color;
    PRINTF(begin, "%s: begin the scene", name);
    PRINTF(end, "%s: end the scene", name);
    if (order == ORDER_NOTIFICATION)
        PRINTF(wait, "%s: notification wait", name);
    PRINTF(copy, "%s: copy", name);
    PRINTF(transfer_finish, "%s: transfer finish", name);
    PRINTF(copied.color, "%s: copied words of the scene color", name);
    PRINTF(copied.old, "%s: copied words with the old pattern", name);
    PRINTF(copied.base, "%s: destination words with the fill word", name);
    PRINTF(copied.other, "%s: destination words with another value", name);
    PRINTF(drawn, "%s: surface words of the scene color", name);
}

// A fill writes B, then a scene samples B as a texture. Each order fills its own color, so texture
// data left from the case before can't look like this fill.
static void fill_then_scene(const char *name, enum order order) {
    const unsigned int color = GREEN | (unsigned int)order << 16;
    fill_old(b_mem);
    fill_words(surface_mem, 0);
    region[1] = 0;
    const SceGxmNotification n = { region + 1, 2 };
    SceGxmSyncObject *sync = order == ORDER_SYNC_OBJECT ? sync_object : NULL;
    unsigned int fill_flags = 0, scene_flags = 0;
    if (order == ORDER_FRAGMENT_FLAGS) {
        fill_flags = SCE_GXM_TRANSFER_FRAGMENT_SYNC;
        scene_flags = SCE_GXM_SCENE_FRAGMENT_TRANSFER_SYNC;
    } else if (order == ORDER_VERTEX_FLAGS) {
        fill_flags = SCE_GXM_TRANSFER_VERTEX_SYNC;
        scene_flags = SCE_GXM_SCENE_VERTEX_TRANSFER_SYNC;
    }

    const int fill = fill_image(b_mem, color, sync, fill_flags, order == ORDER_NOTIFICATION ? &n : NULL);
    int wait = 0;
    if (order == ORDER_WAIT)
        wait = sceGxmTransferFinish();
    else if (order == ORDER_NOTIFICATION)
        wait = fill < 0 ? fill : sceGxmNotificationWait(&n);
    const int begin = begin_scene(scene_flags, sync);
    render_textured_rect(texture_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
    const int end = sceGxmEndScene(render_context, NULL, NULL);
    sceGxmFinish(render_context);
    const int transfer_finish = sceGxmTransferFinish();

    const counts drawn = count_words(surface_mem, color, 0);
    const int filled = count_words(b_mem, color, FILL_WORD).color;
    PRINTF(fill, "%s: fill", name);
    if (order == ORDER_WAIT)
        PRINTF(wait, "%s: transfer finish between", name);
    else if (order == ORDER_NOTIFICATION)
        PRINTF(wait, "%s: notification wait", name);
    PRINTF(begin, "%s: begin the scene", name);
    PRINTF(end, "%s: end the scene", name);
    PRINTF(transfer_finish, "%s: transfer finish", name);
    PRINTF(drawn.color, "%s: surface words of the fill color", name);
    PRINTF(drawn.old, "%s: surface words with the old pattern", name);
    PRINTF(drawn.base, "%s: surface words with 0", name);
    PRINTF(drawn.other, "%s: surface words with another value", name);
    PRINTF(filled, "%s: texture words of the fill color", name);
}

// A fill writes B, then a copy reads it
static void fill_then_copy(const char *name, enum order order) {
    fill_old(b_mem);
    fill_words(a_mem, FILL_WORD);
    SceGxmSyncObject *sync = order == ORDER_SYNC_OBJECT ? sync_object : NULL;
    unsigned int flags = 0;
    if (order == ORDER_FRAGMENT_FLAGS)
        flags = SCE_GXM_TRANSFER_FRAGMENT_SYNC;
    else if (order == ORDER_VERTEX_FLAGS)
        flags = SCE_GXM_TRANSFER_VERTEX_SYNC;

    const int fill = fill_image(b_mem, BLUE, sync, flags, NULL);
    const int copy = copy_image(b_mem, a_mem, sync, flags, NULL);
    const int transfer_finish = sceGxmTransferFinish();

    const counts copied = count_words(a_mem, BLUE, FILL_WORD);
    PRINTF(fill, "%s: fill", name);
    PRINTF(copy, "%s: copy", name);
    PRINTF(transfer_finish, "%s: transfer finish", name);
    PRINTF(copied.color, "%s: copied words of the fill color", name);
    PRINTF(copied.old, "%s: copied words with the old pattern", name);
    PRINTF(copied.base, "%s: destination words with the fill word", name);
    PRINTF(copied.other, "%s: destination words with another value", name);
}

struct fill_format {
    const char *name;
    SceGxmTransferFormat format;
    unsigned int bytes;
};

static const struct fill_format fill_formats[] = {
    { "U8_R", SCE_GXM_TRANSFER_FORMAT_U8_R, 1 },
    { "U4U4U4U4_ABGR", SCE_GXM_TRANSFER_FORMAT_U4U4U4U4_ABGR, 2 },
    { "U1U5U5U5_ABGR", SCE_GXM_TRANSFER_FORMAT_U1U5U5U5_ABGR, 2 },
    { "U5U6U5_BGR", SCE_GXM_TRANSFER_FORMAT_U5U6U5_BGR, 2 },
    { "U8U8_GR", SCE_GXM_TRANSFER_FORMAT_U8U8_GR, 2 },
    { "U8U8U8_BGR", SCE_GXM_TRANSFER_FORMAT_U8U8U8_BGR, 3 },
    { "U8U8U8U8_ABGR", SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR, 4 },
    { "U2U10U10U10_ABGR", SCE_GXM_TRANSFER_FORMAT_U2U10U10U10_ABGR, 4 },
};

// The bytes of pixel (x, y) of an image with a stride of FORMAT_STRIDE pixels, as a little endian number
static unsigned int read_pixel(volatile unsigned char *bytes, unsigned int x, unsigned int y, unsigned int size) {
    const unsigned int offset = (y * FORMAT_STRIDE + x) * size;
    unsigned int value = 0;
    for (unsigned int i = 0; i < size; i++)
        value |= (unsigned int)bytes[offset + i] << (8 * i);
    return value;
}

static void fill_format_case(const struct fill_format *ff) {
    volatile unsigned char *bytes = (volatile unsigned char *)a_mem;
    for (int i = 0; i < BLOCK_SIZE; i++)
        bytes[i] = FILL_BYTE;
    const int fill = sceGxmTransferFill(FORMAT_COLOR, ff->format, (void *)a_mem, 2, 1, 4, 2,
                                        (int)(FORMAT_STRIDE * ff->bytes), NULL, 0, NULL);
    const int transfer_finish = sceGxmTransferFinish();

    int changed = 0, first = -1;
    for (int i = 0; i < BLOCK_SIZE; i++) {
        if (bytes[i] != FILL_BYTE) {
            changed++;
            if (first < 0)
                first = i;
        }
    }
    const unsigned int first_pixel = read_pixel(bytes, 2, 1, ff->bytes);
    const unsigned int last_pixel = read_pixel(bytes, 5, 2, ff->bytes);
    PRINTF(fill, "fill %s: fill", ff->name);
    PRINTF(transfer_finish, "fill %s: transfer finish", ff->name);
    if (fill < 0)
        return;
    PRINTF(changed, "fill %s: bytes changed", ff->name);
    PRINTF(first, "fill %s: first changed byte", ff->name);
    PRINTF(first_pixel, "fill %s: pixel (2, 1)", ff->name);
    PRINTF(last_pixel, "fill %s: pixel (5, 2)", ff->name);
}

// Pixel p of block k of the downscale source: p 0 is the top left, 1 the top right, 2 the bottom
// left and 3 the bottom right. Red is k in the top left pixel and 0 in the others, green steps by
// its own amount, blue is 2 * k plus 1, 0, 1 and 2, which the average of the four and the average
// of the two rounded down row averages round differently, and alpha is 0xFF except in the bottom
// right pixel.
static const unsigned int downscale_blue_steps[4] = { 1, 0, 1, 2 };

static unsigned int downscale_source(unsigned int k, unsigned int p) {
    const unsigned int r = p == 0 ? k : 0;
    const unsigned int g = (k * 37 + p * 91) & 0xFF;
    const unsigned int b = 2 * k + downscale_blue_steps[p];
    const unsigned int a = p == 3 ? (k * 5) & 0xFF : 0xFF;
    return a << 24 | b << 16 | g << 8 | r;
}

static const char *const downscale_model_names[DOWNSCALE_MODELS] = {
    "the average of the four rounded down",
    "the average of the four rounded to nearest with halves up",
    "the average of the two row averages, all rounded to nearest with halves up",
    "the average of the two row averages, all rounded down",
    "the top left pixel",
};

// One channel of a downscaled pixel by model, from the four source values
static unsigned int downscale_model(int model, const unsigned int v[4]) {
    const unsigned int sum = v[0] + v[1] + v[2] + v[3];
    if (model == 0)
        return sum >> 2;
    if (model == 1)
        return (sum + 2) >> 2;
    if (model == 2)
        return (((v[0] + v[1] + 1) >> 1) + ((v[2] + v[3] + 1) >> 1) + 1) >> 1;
    if (model == 3)
        return (((v[0] + v[1]) >> 1) + ((v[2] + v[3]) >> 1)) >> 1;
    return v[0];
}

static void downscale_case(void) {
    fill_words(a_mem, FILL_WORD);
    fill_words(b_mem, 0);
    for (unsigned int k = 0; k < DOWNSCALE_BLOCKS; k++) {
        const unsigned int x = (k % 8) * 2, y = (k / 8) * 2;
        for (unsigned int p = 0; p < 4; p++)
            b_mem[(y + p / 2) * DOWNSCALE_SIZE + x + p % 2] = downscale_source(k, p);
    }
    const int result = sceGxmTransferDownscale(FORMAT, (const void *)b_mem, 0, 0, DOWNSCALE_SIZE, DOWNSCALE_SIZE,
                                               DOWNSCALE_SIZE * 4, FORMAT, (void *)a_mem, 0, 0,
                                               DOWNSCALE_SIZE / 2 * 4, NULL, 0, NULL);
    const int transfer_finish = sceGxmTransferFinish();

    unsigned int out[DOWNSCALE_BLOCKS];
    for (unsigned int k = 0; k < DOWNSCALE_BLOCKS; k++)
        out[k] = a_mem[k];
    int changed = 0;
    for (int i = 0; i < WORDS; i++)
        changed += a_mem[i] != FILL_WORD;
    PRINT("downscale: downscale", result);
    PRINT("downscale: transfer finish", transfer_finish);
    if (result < 0)
        return;
    PRINT("downscale: destination words changed", changed);
    for (int model = 0; model < DOWNSCALE_MODELS; model++) {
        int matches = 0;
        for (unsigned int k = 0; k < DOWNSCALE_BLOCKS; k++) {
            for (unsigned int c = 0; c < 4; c++) {
                unsigned int v[4];
                for (unsigned int p = 0; p < 4; p++)
                    v[p] = (downscale_source(k, p) >> (8 * c)) & 0xFF;
                matches += ((out[k] >> (8 * c)) & 0xFF) == downscale_model(model, v);
            }
        }
        PRINTF(matches, "downscale: channels that match %s", downscale_model_names[model]);
    }
    static const unsigned int shown[] = { 1, 2, 3, 5 };
    for (unsigned int s = 0; s < sizeof(shown) / sizeof(shown[0]); s++)
        PRINTF(out[shown[s]], "downscale: block %u", shown[s]);
}

static const unsigned int key_class_words[KEY_CLASSES] = { 0xFF00FF00u, 0x0000FF00u, 0xFF00FF01u, 0xFF123456u };
static const char *const key_class_names[KEY_CLASSES] = { "the key", "the key with alpha 0", "the key with red 1",
                                                          "0xFF123456" };

static void color_key_case(const char *name, unsigned int mask, SceGxmTransferColorKeyMode mode) {
    fill_words(a_mem, FILL_WORD);
    fill_words(b_mem, 0);
    for (int i = 0; i < KEY_SIZE * KEY_SIZE; i++)
        b_mem[i] = key_class_words[i % KEY_CLASSES];
    const int result = sceGxmTransferCopy(KEY_SIZE, KEY_SIZE, KEY_VALUE, mask, mode, FORMAT, LINEAR,
                                          (const void *)b_mem, 0, 0, KEY_SIZE * 4, FORMAT, LINEAR, (void *)a_mem, 0, 0,
                                          KEY_SIZE * 4, NULL, 0, NULL);
    const int transfer_finish = sceGxmTransferFinish();

    int written[KEY_CLASSES] = { 0 };
    int kept = 0, other = 0, outside = 0;
    for (int i = 0; i < WORDS; i++) {
        const unsigned int word = a_mem[i];
        if (i >= KEY_SIZE * KEY_SIZE)
            outside += word != FILL_WORD;
        else if (word == b_mem[i])
            written[i % KEY_CLASSES]++;
        else if (word == FILL_WORD)
            kept++;
        else
            other++;
    }
    PRINTF(result, "color key %s: copy", name);
    PRINTF(transfer_finish, "color key %s: transfer finish", name);
    if (result < 0)
        return;
    for (int c = 0; c < KEY_CLASSES; c++)
        PRINTF(written[c], "color key %s: pixels of %s copied", name, key_class_names[c]);
    PRINTF(kept, "color key %s: pixels with the fill word", name);
    PRINTF(other, "color key %s: pixels with another value", name);
    PRINTF(outside, "color key %s: words past the copy changed", name);
}

enum notify_kind { NOTIFY_KIND_FILL, NOTIFY_KIND_COPY, NOTIFY_KIND_DOWNSCALE };

static void notification_case(const char *name, enum notify_kind kind) {
    fill_words(a_mem, FILL_WORD);
    if (kind == NOTIFY_KIND_DOWNSCALE)
        fill_words(b_mem, NOTIFY_GRAY);
    else
        fill_old(b_mem);
    region[1] = 0;
    const SceGxmNotification n = { region + 1, 3 + (unsigned int)kind };

    int result;
    if (kind == NOTIFY_KIND_FILL)
        result = fill_image(a_mem, NOTIFY_FILL, NULL, 0, &n);
    else if (kind == NOTIFY_KIND_COPY)
        result = copy_image(b_mem, a_mem, NULL, 0, &n);
    else
        result = sceGxmTransferDownscale(FORMAT, (const void *)b_mem, 0, 0, SIZE, SIZE, STRIDE_BYTES, FORMAT,
                                         (void *)a_mem, 0, 0, STRIDE_BYTES, NULL, 0, &n);
    const int wait = result < 0 ? result : sceGxmNotificationWait(&n);

    int done = 0;
    for (int i = 0; i < WORDS; i++) {
        const unsigned int word = a_mem[i];
        if (kind == NOTIFY_KIND_FILL)
            done += word == NOTIFY_FILL;
        else if (kind == NOTIFY_KIND_COPY)
            done += word == old_word(i);
        else
            done += i % SIZE < SIZE / 2 && i / SIZE < SIZE / 2 && word == NOTIFY_GRAY;
    }
    const unsigned int value = region[1];
    const int transfer_finish = sceGxmTransferFinish();
    PRINTF(result, "%s notification: transfer", name);
    PRINTF(wait, "%s notification: notification wait", name);
    PRINTF(done, "%s notification: pixels written when the wait returned", name);
    PRINTF(value, "%s notification: notification value", name);
    PRINTF(transfer_finish, "%s notification: transfer finish", name);
}

static volatile unsigned int *make_block(const char *name) {
    int error = 0;
    volatile unsigned int *mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINTF(error, "make the %s", name);
    if (mem == NULL)
        test_exit();
    return mem;
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    region = sceGxmGetNotificationRegion();

    surface_mem = make_block("surface memory");
    a_mem = make_block("memory of A");
    b_mem = make_block("memory of B");

    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("make the render target", created);
    if (created < 0)
        test_exit();
    const int inited = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                              SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                              SIZE, SIZE, SIZE, (void *)surface_mem);
    PRINT("init the color surface", inited);
    if (inited < 0)
        test_exit();
    const int synced = sceGxmSyncObjectCreate(&sync_object);
    PRINT("make the sync object", synced);
    if (synced < 0)
        test_exit();
    const int texture_init = sceGxmTextureInitLinear(&texture, (const void *)b_mem,
                                                     SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SIZE, SIZE, 0);
    PRINT("init texture B", texture_init);
    if (texture_init < 0)
        test_exit();
    sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    int program_error = 0;
    texture_program = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &program_error);
    PRINT("make the texture program", program_error);
    if (texture_program == NULL)
        test_exit();

    scene_then_copy("scene then copy, finish between", ORDER_WAIT);
    scene_then_copy("scene then copy, fragment notification wait between", ORDER_NOTIFICATION);
    scene_then_copy("scene then copy, one sync object", ORDER_SYNC_OBJECT);
    scene_then_copy("scene then copy, fragment transfer sync flags", ORDER_FRAGMENT_FLAGS);

    fill_then_scene("fill then scene, transfer finish between", ORDER_WAIT);
    fill_then_scene("fill then scene, fill notification wait between", ORDER_NOTIFICATION);
    fill_then_scene("fill then scene, one sync object", ORDER_SYNC_OBJECT);
    fill_then_scene("fill then scene, fragment transfer sync flags", ORDER_FRAGMENT_FLAGS);
    fill_then_scene("fill then scene, vertex transfer sync flags", ORDER_VERTEX_FLAGS);

    fill_then_copy("fill then copy, one sync object", ORDER_SYNC_OBJECT);
    fill_then_copy("fill then copy, fragment sync flags", ORDER_FRAGMENT_FLAGS);
    fill_then_copy("fill then copy, vertex sync flags", ORDER_VERTEX_FLAGS);

    for (unsigned int f = 0; f < sizeof(fill_formats) / sizeof(fill_formats[0]); f++)
        fill_format_case(&fill_formats[f]);

    downscale_case();

    color_key_case("none", 0x00FFFFFFu, SCE_GXM_TRANSFER_COLORKEY_NONE);
    color_key_case("reject", 0x00FFFFFFu, SCE_GXM_TRANSFER_COLORKEY_REJECT);
    color_key_case("pass", 0x00FFFFFFu, SCE_GXM_TRANSFER_COLORKEY_PASS);
    color_key_case("reject, mask 0xFFFFFFFF", 0xFFFFFFFFu, SCE_GXM_TRANSFER_COLORKEY_REJECT);
    color_key_case("pass, mask 0xFFFFFFFF", 0xFFFFFFFFu, SCE_GXM_TRANSFER_COLORKEY_PASS);
    color_key_case("reject, mask 0x0000FF00", 0x0000FF00u, SCE_GXM_TRANSFER_COLORKEY_REJECT);

    notification_case("fill", NOTIFY_KIND_FILL);
    notification_case("copy", NOTIFY_KIND_COPY);
    notification_case("downscale", NOTIFY_KIND_DOWNSCALE);

    test_exit();
    return 0;
}
