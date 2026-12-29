// Which transfer calls work in the display queue callback, which runs on a thread of its own.
//
// The callback of one display queue entry fills 16 by 16 pixels of U8U8U8U8_ABGR, copies and downscales as many that the
// CPU wrote before, waits with sceGxmTransferFinish(), and calls each transfer once more with a width of 0, whose own
// error is another one. The main thread waits for the callback, makes the same calls with images of its own, and prints
// the results of both. Then it prints how many pixels each transfer wrote. No transfer reads what another one writes.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define BLOCK_SIZE 0x100000
#define SIZE 16
#define STRIDE (SIZE * 4)
#define U8U8U8U8 SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR
#define LINEAR SCE_GXM_TRANSFER_LINEAR
#define COLOR 0x11223344u
// Bytes from one image to the next: what is copied and downscaled, then the filled, the copied and the downscaled image
#define NEXT_IMAGE 0x4000

struct results {
    int fill, copy, downscale, finish;
    int empty_fill, empty_copy, empty_downscale;
};

static char *mapped;
static struct results in_callback;

static int fill(char *images, unsigned int width) {
    return sceGxmTransferFill(COLOR, U8U8U8U8, images + NEXT_IMAGE, 0, 0, width, SIZE, STRIDE, NULL, 0, NULL);
}

static int copy(char *images, unsigned int width) {
    return sceGxmTransferCopy(width, SIZE, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE, U8U8U8U8, LINEAR, images, 0, 0, STRIDE,
                              U8U8U8U8, LINEAR, images + 2 * NEXT_IMAGE, 0, 0, STRIDE, NULL, 0, NULL);
}

static int downscale(char *images, unsigned int width) {
    return sceGxmTransferDownscale(U8U8U8U8, images, 0, 0, width, SIZE, STRIDE, U8U8U8U8, images + 3 * NEXT_IMAGE, 0, 0,
                                   STRIDE, NULL, 0, NULL);
}

static struct results transfer(char *images) {
    struct results r;
    r.fill = fill(images, SIZE);
    r.copy = copy(images, SIZE);
    r.downscale = downscale(images, SIZE);
    r.finish = sceGxmTransferFinish();
    r.empty_fill = fill(images, 0);
    r.empty_copy = copy(images, 0);
    r.empty_downscale = downscale(images, 0);
    return r;
}

static void init_images(char *images) {
    volatile unsigned int *const pixels = (volatile unsigned int *)images;
    for (int i = 0; i < 4 * NEXT_IMAGE / 4; i++)
        pixels[i] = i < SIZE * SIZE ? COLOR : 0;
}

static void display_callback(const void *data) {
    (void)data;
    in_callback = transfer(mapped);
}

static void print_results(const char *where, const struct results *r) {
    PRINTF(r->fill, "%s: fill", where);
    PRINTF(r->copy, "%s: copy", where);
    PRINTF(r->downscale, "%s: downscale", where);
    PRINTF(r->finish, "%s: finish", where);
    PRINTF(r->empty_fill, "%s: fill with a width of 0", where);
    PRINTF(r->empty_copy, "%s: copy with a width of 0", where);
    PRINTF(r->empty_downscale, "%s: downscale with a width of 0", where);
}

static void print_pixels(const char *where, const char *images) {
    static const char *const names[] = { "filled", "copied", "downscaled" };
    for (int image = 0; image < 3; image++) {
        const volatile unsigned int *pixels = (const volatile unsigned int *)(images + (image + 1) * NEXT_IMAGE);
        int count = 0;
        for (int i = 0; i < SIZE * SIZE; i++)
            count += pixels[i] == COLOR;
        PRINTF(count, "%s: pixels %s", where, names[image]);
    }
}

int main(void) {
    SceGxmInitializeParams init = { 0 };
    init.displayQueueMaxPendingCount = 1;
    init.displayQueueCallback = display_callback;
    init.displayQueueCallbackDataSize = 4;
    init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    int error = sceGxmInitialize(&init);
    if (error < 0) {
        PRINT("initialize libgxm", error);
        test_exit();
    }
    const SceUID block = sceKernelAllocMemBlock("images", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, BLOCK_SIZE, NULL);
    error = block;
    if (error >= 0)
        error = sceKernelGetMemBlockBase(block, (void **)&mapped);
    if (error >= 0)
        error = sceGxmMapMemory(mapped, BLOCK_SIZE, SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE);
    if (error < 0) {
        PRINT("map the images", error);
        test_exit();
    }
    char *const second = mapped + BLOCK_SIZE / 2;
    init_images(mapped);
    init_images(second);

    SceGxmSyncObject *old_buffer, *new_buffer;
    error = sceGxmSyncObjectCreate(&old_buffer);
    if (error >= 0)
        error = sceGxmSyncObjectCreate(&new_buffer);
    if (error < 0) {
        PRINT("create the sync objects", error);
        test_exit();
    }
    const int data = 0;
    PRINT("add the display queue entry", sceGxmDisplayQueueAddEntry(old_buffer, new_buffer, &data));
    PRINT("wait for its callback", sceGxmDisplayQueueFinish());
    print_results("in the callback", &in_callback);
    print_pixels("in the callback", mapped);

    const struct results after = transfer(second);
    print_results("on the main thread", &after);
    print_pixels("on the main thread", second);

    PRINT("destroy the sync object", sceGxmSyncObjectDestroy(old_buffer));
    PRINT("destroy the other", sceGxmSyncObjectDestroy(new_buffer));
    PRINT("unmap the images", sceGxmUnmapMemory(mapped));
    PRINT("terminate libgxm", sceGxmTerminate());
    test_exit();
    return 0;
}
