// What sceImeOpen gives when main memory can't hold the 16 KiB an open takes. With the IME module
// loaded, the test opens and closes the IME once, so the kernel takes the pages its own objects
// need, which it keeps. Then it fills main memory with USER_RW blocks of 16 MiB, 1 MiB and 64 KiB
// until each size is refused. A size that gets no block frees the newest bigger block and fills
// again, so at least one block of each size is live. Then the test frees a 64 KiB block and fills
// the rest with 4 KiB blocks, so at least 16 of them are live. The test prints:
// - an open with main memory full, and a close after it
// - an open after 3 of the 4 KiB blocks are freed, so at least 12 KiB and less than 16 KiB are free,
//   and a close after it
// - an open after a 4th one is freed, so at least 16 KiB are free, and a close after it
// Everything is freed at the end.
//
// On a PS Vita TV on firmware 3.65 the open with main memory full and the open after 3 blocks are
// freed give 0x80100705 (CONNECTION_FAILED), and the close after each gives 0x80100701 (NOT_OPENED).
// After the 4th block is freed the open and the close work.
#include <psp2/kernel/sysmem.h>
#include <psp2/libime.h>
#include <psp2/sysmodule.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000
#define MAX_TEXT 16
#define MAX_FILL 160

static SceUInt8 work[SCE_IME_WORK_BUFFER_SIZE] __attribute__((aligned(16)));
static SceWChar16 text[SCE_IME_MAX_PREEDIT_LENGTH + MAX_TEXT + 1];
static SceUID fill_blocks[MAX_FILL];
static int fill_count;
static int fill_limit_hit;

static void handler(void *arg, const SceImeEventData *e) {
    (void)arg;
    (void)e;
}

// Makes blocks of size until one is refused, and returns how many
static int fill(SceSize size) {
    const int first = fill_count;
    while (fill_count < MAX_FILL) {
        const SceUID block = sceKernelAllocMemBlock("fill", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, size, NULL);
        if (block < 0)
            return fill_count - first;
        fill_blocks[fill_count++] = block;
    }
    fill_limit_hit = 1;
    return fill_count - first;
}

static int open_ime(void) {
    SceImeParam param;
    sceImeParamInit(&param);
    param.supportedLanguages = SCE_IME_LANGUAGE_ENGLISH;
    param.type = SCE_IME_TYPE_DEFAULT;
    param.work = work;
    param.handler = handler;
    param.maxTextLength = MAX_TEXT;
    param.inputTextBuffer = text;
    param.enterLabel = SCE_IME_ENTER_LABEL_DEFAULT;
    return sceImeOpen(&param);
}

// Frees the newest live fill block
static int free_last(void) {
    return sceKernelFreeMemBlock(fill_blocks[--fill_count]);
}

// Fills with blocks of size, and when none fits, frees the newest bigger block and fills again
static int fill_some(SceSize size) {
    const int count = fill(size);
    if (count > 0 || fill_count == 0)
        return count;
    free_last();
    return fill(size);
}

int main(void) {
    const int loaded = sceSysmoduleLoadModule(SCE_SYSMODULE_IME);
    const int warm_up_open = open_ime();
    const int warm_up_close = sceImeClose();

    fill(16 * MIB);
    fill_some(MIB);
    const int big_blocks = fill_some(64 * KIB);
    const int free_big = big_blocks > 0 ? free_last() : -1;
    const int small_blocks = fill(4 * KIB);
    const int full_open = open_ime();
    const int full_close = sceImeClose();

    int free_three = 0;
    for (int i = 0; i < 3 && small_blocks >= 4; i++)
        free_three |= free_last();
    const int twelve_open = open_ime();
    const int twelve_close = sceImeClose();
    const int free_fourth = small_blocks >= 4 ? free_last() : -1;
    const int sixteen_open = open_ime();
    const int sixteen_close = sceImeClose();
    while (fill_count > 0)
        free_last();

    PRINT("load the IME module", loaded);
    PRINT("the warm up open", warm_up_open);
    PRINT("the warm up close", warm_up_close);
    PRINT("the fill stayed under its block limit", !fill_limit_hit);
    PRINT("free a 64 KiB block", free_big);
    PRINT("at least 16 4 KiB blocks", small_blocks >= 16);
    PRINT("open with main memory full", full_open);
    PRINT("close after it", full_close);
    PRINT("free 3 of the 4 KiB blocks", free_three);
    PRINT("open after 3 are freed", twelve_open);
    PRINT("close after it", twelve_close);
    PRINT("free a 4th one", free_fourth);
    PRINT("open after a 4th is freed", sixteen_open);
    PRINT("close after it", sixteen_close);
    test_exit();
    return 0;
}
