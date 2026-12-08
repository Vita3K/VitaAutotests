// The memory sceImeOpen uses. The app gives the IME a work buffer of SCE_IME_WORK_BUFFER_SIZE bytes and
// a text buffer of SCE_IME_MAX_PREEDIT_LENGTH + maxTextLength + 1 characters. With the IME module
// loaded, the test keeps a 1 MiB USER_RW block aside, fills the rest of main memory with USER_RW
// blocks of 16 MiB, 1 MiB, 64 KiB and 4 KiB until each size is refused, frees the 1 MiB block and
// opens and closes the IME once, so the kernel takes the pages its own objects need, which it keeps.
// The free memory is then the biggest USER_RW block that fits, found page by page with one probe
// block live at a time. The test prints:
// - the KiB of main memory the open takes and whether the close gives them back
// - the blocks of the main partition the open adds, found by walking it with
//   sceKernelGetMemBlockInfoByAddr before and after: how many, and the type and size of each
// - with the IME open, how many pages of the 1 MiB hole sceKernelFindMemBlockByAddr gives
//   0x80024501 (INVALID_UID) for, which is what it gives for a block the app has no UID for
// - whether an event reaches the handler within 5 s of sceImeUpdate calls, the first one's ID, and
//   for the open event its rect
// - where that event is: in the work buffer, in the text buffer, on the stack of the thread that
//   calls sceImeUpdate, or none of them
// - an open while the IME is open, the same open and close a second time, a close while it is
//   closed, and whether the free memory is the same after them
// Everything is freed at the end.
//
// On a PS Vita TV on firmware 3.65 the open takes 16 KiB of main memory that is no block the app can
// see or find, and each close gives all of it back. The open event reaches the handler from
// sceImeUpdate, on the stack of the thread that calls it, with the rect x 0, y 237, width 960 and
// height 307. An open while the IME is open gives 0x80100700 (ALREADY_OPENED) and a close while it
// is closed 0x80100701 (NOT_OPENED).
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/libime.h>
#include <psp2/sysmodule.h>
#include <stdint.h>

#include "test.h"

#define KIB 0x400
#define MIB 0x100000
#define MAX_TEXT 16
#define MAX_FILL 96
#define MAX_BLOCKS 512
#define MAIN_START 0x81000000u
#define MAIN_END 0xA0000000u

static SceUInt8 work[SCE_IME_WORK_BUFFER_SIZE] __attribute__((aligned(16)));
static SceWChar16 text[SCE_IME_MAX_PREEDIT_LENGTH + MAX_TEXT + 1];
static SceUID fill_blocks[MAX_FILL];
static int fill_count;

static volatile int events;
static SceUInt32 first_id;
static uintptr_t first_event;
static SceImeRect first_rect;

typedef struct Block {
    uintptr_t base;
    SceSize size;
    SceUInt32 type;
} Block;

static Block closed_blocks[MAX_BLOCKS], open_blocks[MAX_BLOCKS];

static void handler(void *arg, const SceImeEventData *e) {
    (void)arg;
    if (events == 0) {
        first_event = (uintptr_t)e;
        first_id = e->id;
        first_rect = e->param.rect;
    }
    events++;
}

static SceUID alloc_rw(const char *name, SceSize size) {
    return sceKernelAllocMemBlock(name, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, size, NULL);
}

// Makes blocks of size until one is refused
static void fill(SceSize size) {
    while (fill_count < MAX_FILL) {
        const SceUID block = alloc_rw("fill", size);
        if (block < 0)
            return;
        fill_blocks[fill_count++] = block;
    }
}

// The biggest USER_RW block that fits, to the page, with one probe block live at a time
static SceSize biggest_block(void) {
    SceSize low = 0, high = 2 * MIB;
    while (high - low > 4 * KIB) {
        const SceSize mid = (low + high) / 2 & ~(4 * KIB - 1);
        const SceUID block = alloc_rw("probe", mid);
        if (block < 0) {
            high = mid;
            continue;
        }
        sceKernelFreeMemBlock(block);
        low = mid;
    }
    return low;
}

// Fills blocks with the blocks of the main partition in address order, and returns how many, or
// -1 when there are more than it holds
static int walk(Block *blocks) {
    int count = 0;
    for (uintptr_t addr = MAIN_START; addr < MAIN_END;) {
        SceKernelMemBlockInfo info = { .size = sizeof(info) };
        if (sceKernelGetMemBlockInfoByAddr((void *)addr, &info) != 0) {
            addr += 4 * KIB;
            continue;
        }
        if (count == MAX_BLOCKS)
            return -1;
        blocks[count++] = (Block){ (uintptr_t)info.mappedBase, info.mappedSize, info.type };
        addr = (uintptr_t)info.mappedBase + info.mappedSize;
    }
    return count;
}

static int listed(const Block *blocks, int count, const Block *block) {
    for (int i = 0; i < count; i++)
        if (blocks[i].base == block->base && blocks[i].size == block->size)
            return 1;
    return 0;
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

static int in(uintptr_t addr, uintptr_t base, SceSize size) {
    return addr - base < size;
}

int main(void) {
    const int loaded = sceSysmoduleLoadModule(SCE_SYSMODULE_IME);
    SceKernelThreadInfo thread = { .size = sizeof(thread) };
    sceKernelGetThreadInfo(0, &thread);

    const SceUID aside = alloc_rw("aside", MIB);
    void *aside_base = NULL;
    sceKernelGetMemBlockBase(aside, &aside_base);
    fill(16 * MIB);
    fill(MIB);
    fill(64 * KIB);
    fill(4 * KIB);
    const int free_aside = sceKernelFreeMemBlock(aside);
    const int warm_up_open = open_ime();
    const int warm_up_close = sceImeClose();

    const SceSize before = biggest_block();
    const int closed_count = walk(closed_blocks);
    events = 0;
    const int opened = open_ime();
    const SceSize open_size = biggest_block();
    const int open_count = walk(open_blocks);
    int no_uid_pages = 0;
    for (uintptr_t addr = (uintptr_t)aside_base; addr < (uintptr_t)aside_base + MIB; addr += 4 * KIB)
        no_uid_pages += sceKernelFindMemBlockByAddr((void *)addr, 0) == (int)0x80024501;
    TEST_WAIT_FOR((sceImeUpdate(), events > 0));
    const int got_event = events > 0;
    const int open_while_open = open_ime();
    const int closed = sceImeClose();
    const SceSize closed_size = biggest_block();

    const int opened_again = open_ime();
    const int closed_again = sceImeClose();
    const int close_while_closed = sceImeClose();
    const SceSize again_size = biggest_block();
    for (int i = 0; i < fill_count; i++)
        sceKernelFreeMemBlock(fill_blocks[i]);

    PRINT("load the IME module", loaded);
    PRINT("make the 1 MiB block kept aside", test_created(aside));
    PRINT("the fill got some blocks", fill_count > 0);
    PRINT("the fill stayed under its block limit", fill_count < MAX_FILL);
    PRINT("free the 1 MiB block", free_aside);
    PRINT("the warm up open", warm_up_open);
    PRINT("the warm up close", warm_up_close);
    PRINT("the biggest block that fits is over 960 KiB", before > 960 * KIB);
    PRINT("open", opened);
    PRINT("KiB of main memory the open takes", (before - open_size) / KIB);
    PRINT("the walks fit their block limit", closed_count >= 0 && open_count >= 0);
    int added = 0;
    for (int i = 0; i < open_count; i++) {
        if (listed(closed_blocks, closed_count, &open_blocks[i]))
            continue;
        PRINTF(open_blocks[i].type, "added block %d: its type", added);
        PRINTF(open_blocks[i].size / KIB, "added block %d: its KiB", added);
        added++;
    }
    PRINT("blocks of the main partition the open adds", added);
    PRINT("pages of the hole with a block the app has no UID for", no_uid_pages);
    PRINT("an event reaches the handler", got_event);
    if (got_event) {
        PRINT("the first event's ID", first_id);
        if (first_id == SCE_IME_EVENT_OPEN) {
            PRINT("the open event's rect x", first_rect.x);
            PRINT("the open event's rect y", first_rect.y);
            PRINT("the open event's rect width", first_rect.width);
            PRINT("the open event's rect height", first_rect.height);
        }
        PRINT("the event is in the work buffer", in(first_event, (uintptr_t)work, sizeof(work)));
        PRINT("the event is in the text buffer", in(first_event, (uintptr_t)text, sizeof(text)));
        PRINT("the event is on the calling thread's stack", in(first_event, (uintptr_t)thread.stack, thread.stackSize));
    }
    PRINT("open while it is open", open_while_open);
    PRINT("close", closed);
    PRINT("after the close, the free memory is the same", closed_size == before);
    PRINT("open a second time", opened_again);
    PRINT("close a second time", closed_again);
    PRINT("close while it is closed", close_while_closed);
    PRINT("after them, the free memory is the same", again_size == before);
    test_exit();
    return 0;
}
