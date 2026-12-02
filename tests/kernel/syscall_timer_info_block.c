// _sceKernelGetTimerInfo, called directly, with its third argument, the 8 byte block {size, reserved}
// that gives the size of the info buffer, and with the info buffer. The timer is stopped and never
// fires, and U is a UID that isn't an object. Every buffer is filled with 0xA5 before a call, with
// the size word inside it set to the info size of the case, and the line after a call tells how
// many bytes after the size word and the UID word changed and what the size word holds. The struct
// is 0x60 bytes.
// The cases:
// - the block size and the info size word both 0x60, on the timer and on U
// - block size 0, 8 and 0x20 with an info size word of 0x60
// - an info size word of 0x100 and 0x61 with a block size of 0x60, and an info size word of 0 with a
//   block size of 0x60, on the timer and on U
// - a block size of 0x61 and 0xFFFFFFFF, on the timer, on U and with a NULL info
// - a NULL info with a block of 0x60, on the timer and on U
// - a NULL block, with a NULL info and with a valid info, on the timer and on U
// - a block at the end of a memory block with no page mapped after it, and one 4 bytes before that
//   end so only half of it is mapped, with block size 0 and 0x60
// - an info buffer that ends in the unmapped page, with block sizes 0x60 and 0x30, on the timer and
//   on U
// - an info buffer in read only memory, opened with sceKernelOpenMemBlock with flags 0x10, with
//   block size 0x60 and 0, on the timer and on U
//
// The cases with an unmapped page run after the others, and the read only ones last.
//
// On a PS Vita TV on firmware 3.65 the call reads all 8 bytes of the block first, so a NULL block, one
// at 0x10, one past the end and one with only 4 bytes mapped give 0x80022005, also with a NULL info
// and on U. A NULL info then gives 0x80028241 on U and 0x80020006 on the timer, whatever the block
// size. A block size above 0x60 gives 0x8002710B before U is looked up. The call then reads block
// size bytes of the info, so an info running past the end gives 0x80022005 on U too. U gives
// 0x80028241 and leaves the buffer as it was. An info size word above 0x60 gives 0x8002000B, and
// otherwise the timer's info replaces as many bytes as the size word says, with the size word set to
// 0x60, and block size bytes go back. So block size 0 and 8 change nothing after the UID word, block
// 0x20 changes 0x18 bytes, and a size word of 0 leaves the buffer as it was. A read only info gives
// 0x80022005, on U too.

#include <psp2/kernel/sysmem.h>

#include "block_past_end.h"
#include "syscalls.h"
#include "test.h"
#include "threadmgr_extra.h"

#define UNKNOWN_UID 0x12345
#define KIB 0x400
#define ENABLE_OPEN 0x4000
#define BUF_SIZE 0x100
#define INFO_SIZE 0x60
#define FILL 0xA5

// The option struct games pass, which ends at strBaseBlockName
typedef struct AllocOpt {
    SceSize size;
    SceUInt32 attr;
    SceSize alignment;
    SceUInt32 reserved;
    const char *baseBlockName;
} AllocOpt;

static unsigned char buf[BUF_SIZE] __attribute__((aligned(8)));

// Fills len bytes from out with 0xA5 and sets the first word to size_word
static void prepare(volatile unsigned char *out, unsigned int len, SceSize size_word) {
    for (unsigned int i = 0; i < len; i++)
        out[i] = FILL;
    *(volatile SceSize *)out = size_word;
}

// Prints what a call left in the len bytes at out
static void report(const char *what, int ret, const volatile unsigned char *out, unsigned int len) {
    unsigned int changed = 0;
    // The UID word is skipped, its bytes can be anything
    for (unsigned int i = 2 * sizeof(SceSize); i < len; i++)
        if (out[i] != FILL)
            changed++;
    PRINTF(ret, "%s, result", what);
    PRINTF(changed, "%s, bytes changed after the UID word", what);
    PRINTF(*(const volatile SceSize *)out, "%s, size word after", what);
}

// One call on the buffer in static memory, with the block on the stack
static void probe(const char *what, SceUID uid, SceSize block_size, SceSize info_size_word) {
    const InfoSizeBlock block = { .size = block_size };
    prepare(buf, BUF_SIZE, info_size_word);
    const int ret = syscall_get_timer_info(uid, buf, &block);
    report(what, ret, buf, BUF_SIZE);
}

// One call with the info and the block given as they are, for the cases with a bad pointer
static void probe_at(const char *what, SceUID uid, volatile unsigned char *info, unsigned int len,
    const InfoSizeBlock *block) {
    const int ret = syscall_get_timer_info(uid, (void *)info, block);
    // An info with no mapped bytes to look at only prints the result
    if (len)
        report(what, ret, info, len);
    else
        PRINTF(ret, "%s, result", what);
}

int main(void) {
    AllocOpt opt = { .size = sizeof(opt), .attr = ENABLE_OPEN };
    const SceUID original = sceKernelAllocMemBlock("timer info ro", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
        64 * KIB, (SceKernelAllocMemBlockOpt *)&opt);
    PRINT("allocate the original", test_created(original));
    const SceUID opened = original >= 0 ? sceKernelOpenMemBlock("timer info ro", 0x10) : original;
    PRINT("open it read only", test_created(opened));
    if (opened < 0) {
        if (original >= 0)
            sceKernelFreeMemBlock(original);
        test_exit();
        return 0;
    }
    void *writable_base = NULL;
    void *readable_base = NULL;
    sceKernelGetMemBlockBase(original, &writable_base);
    sceKernelGetMemBlockBase(opened, &readable_base);

    const SceUID timer = sceKernelCreateTimer("timer", 0, NULL);
    PRINT("create the timer", test_created(timer));
    const int found = past_end_open();
    if (found <= 0) {
        if (found == 0)
            test_skip_late("no block with nothing mapped after it");
        else
            test_exit();
        return 0;
    }

    probe("both sizes 0x60", timer, INFO_SIZE, INFO_SIZE);
    probe("both sizes 0x60 on U", UNKNOWN_UID, INFO_SIZE, INFO_SIZE);

    probe("block 0", timer, 0, INFO_SIZE);
    probe("block 8", timer, 8, INFO_SIZE);
    probe("block 0x20", timer, 0x20, INFO_SIZE);
    probe("block 0 on U", UNKNOWN_UID, 0, INFO_SIZE);
    probe("block 8 on U", UNKNOWN_UID, 8, INFO_SIZE);

    probe("size word 0x100", timer, INFO_SIZE, 0x100);
    probe("size word 0x61", timer, INFO_SIZE, 0x61);
    probe("size word 0", timer, INFO_SIZE, 0);
    probe("size word 0x100 on U", UNKNOWN_UID, INFO_SIZE, 0x100);
    probe("size word 0x61 on U", UNKNOWN_UID, INFO_SIZE, 0x61);
    probe("size word 0 on U", UNKNOWN_UID, INFO_SIZE, 0);

    probe("block 0x61", timer, 0x61, INFO_SIZE);
    probe("block 0xFFFFFFFF", timer, 0xFFFFFFFF, INFO_SIZE);
    probe("block 0x61 on U", UNKNOWN_UID, 0x61, INFO_SIZE);
    probe("block 0xFFFFFFFF on U", UNKNOWN_UID, 0xFFFFFFFF, INFO_SIZE);
    probe("block 0x61 with size word 0x100", timer, 0x61, 0x100);
    {
        const InfoSizeBlock block = { .size = 0x61 };
        probe_at("block 0x61 with a NULL info", timer, NULL, 0, &block);
        probe_at("block 0x61 with a NULL info on U", UNKNOWN_UID, NULL, 0, &block);
        const InfoSizeBlock big = { .size = 0xFFFFFFFF };
        probe_at("block 0xFFFFFFFF with a NULL info", timer, NULL, 0, &big);
    }

    {
        const InfoSizeBlock block = { .size = INFO_SIZE };
        probe_at("NULL info", timer, NULL, 0, &block);
        probe_at("NULL info on U", UNKNOWN_UID, NULL, 0, &block);
    }

    // The block at the end of the memory block
    InfoSizeBlock *const half = (InfoSizeBlock *)(past_end_end() - 4);
    const SceSize half_sizes[] = { 0, 0x60, 0x20 };
    const char *const half_names[] = { "half block, size 0", "half block, size 0x60", "half block, size 0x20" };
    for (int i = 0; i < 3; i++) {
        half->size = half_sizes[i];
        prepare(buf, BUF_SIZE, INFO_SIZE);
        probe_at(half_names[i], timer, buf, BUF_SIZE, half);
    }
    half->size = 0x60;
    prepare(buf, BUF_SIZE, INFO_SIZE);
    probe_at("half block on U", UNKNOWN_UID, buf, BUF_SIZE, half);
    prepare(buf, BUF_SIZE, INFO_SIZE);
    probe_at("block past the end", timer, buf, BUF_SIZE, (const InfoSizeBlock *)past_end_end());
    prepare(buf, BUF_SIZE, INFO_SIZE);
    probe_at("block past the end on U", UNKNOWN_UID, buf, BUF_SIZE, (const InfoSizeBlock *)past_end_end());
    prepare(buf, BUF_SIZE, INFO_SIZE);
    probe_at("block at 0x10", timer, buf, BUF_SIZE, (const InfoSizeBlock *)0x10);
    probe_at("block at 0x10 with a NULL info", timer, NULL, 0, (const InfoSizeBlock *)0x10);
    probe_at("block at 0x10 with a NULL info on U", UNKNOWN_UID, NULL, 0, (const InfoSizeBlock *)0x10);

    // The info buffer ends in the unmapped page. The 0x30 bytes before the end are used
    volatile unsigned char *const tail = (volatile unsigned char *)past_end_end() - 0x30;
    const InfoSizeBlock full = { .size = INFO_SIZE };
    const InfoSizeBlock part = { .size = 0x30 };
    prepare(tail, 0x30, INFO_SIZE);
    probe_at("info ending past the end, block 0x60", timer, tail, 0x30, &full);
    prepare(tail, 0x30, INFO_SIZE);
    probe_at("info ending past the end, block 0x60, on U", UNKNOWN_UID, tail, 0x30, &full);
    prepare(tail, 0x30, 0x30);
    probe_at("info ending past the end, block 0x30, size word 0x30", timer, tail, 0x30, &part);
    prepare(tail, 0x30, INFO_SIZE);
    probe_at("info ending past the end, block 0x30, size word 0x60", timer, tail, 0x30, &part);
    prepare(tail, 0x30, INFO_SIZE);
    probe_at("info ending past the end, block 0x30, on U", UNKNOWN_UID, tail, 0x30, &part);
    probe_at("info past the end", timer, (volatile unsigned char *)past_end_end(), 0, &full);
    probe_at("info past the end on U", UNKNOWN_UID, (volatile unsigned char *)past_end_end(), 0, &full);
    probe_at("info at 0x10", timer, (volatile unsigned char *)0x10, 0, &full);

    // A NULL block
    prepare(buf, BUF_SIZE, INFO_SIZE);
    probe_at("NULL block", timer, buf, BUF_SIZE, NULL);
    prepare(buf, BUF_SIZE, INFO_SIZE);
    probe_at("NULL block on U", UNKNOWN_UID, buf, BUF_SIZE, NULL);
    probe_at("NULL block with a NULL info", timer, NULL, 0, NULL);
    probe_at("NULL block with a NULL info on U", UNKNOWN_UID, NULL, 0, NULL);

    // The read only info, last. The writable alias sets what the buffer holds
    volatile unsigned char *const ro_writable = (volatile unsigned char *)writable_base;
    const volatile unsigned char *const ro = (const volatile unsigned char *)readable_base;
    prepare(ro_writable, 0x100, INFO_SIZE);
    probe_at("read only info", timer, (volatile unsigned char *)ro, 0x100, &full);
    prepare(ro_writable, 0x100, INFO_SIZE);
    probe_at("read only info on U", UNKNOWN_UID, (volatile unsigned char *)ro, 0x100, &full);
    prepare(ro_writable, 0x100, INFO_SIZE);
    const InfoSizeBlock none = { .size = 0 };
    probe_at("read only info, block 0", timer, (volatile unsigned char *)ro, 0x100, &none);
    prepare(ro_writable, 0x100, INFO_SIZE);
    probe_at("read only info, block 0, on U", UNKNOWN_UID, (volatile unsigned char *)ro, 0x100, &none);

    sceKernelDeleteTimer(timer);
    past_end_close();
    sceKernelCloseMemBlock(opened);
    sceKernelFreeMemBlock(original);
    test_exit();
    return 0;
}
