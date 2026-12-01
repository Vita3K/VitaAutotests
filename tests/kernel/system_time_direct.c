// The system time and system info syscalls called directly, with the argument blocks libkernel
// builds for them (the info call gets a pointer to {the size, an unused word}). The block for the
// past end cases is found as in out_past_block_end (common/block_past_end.h), and the app itself
// never touches the addresses after it. The cases, in this order:
// - the system time against sceKernelGetSystemTimeWide read before and after, and a second call
//   against the first
// - the info with a size of 0x48 and the info's own size word 0x48, 0x4C and 0, then the sizes
//   0x4C, 0x44 and 0 with the size word 0x48, each with the result, the size word after, the
//   active CPU mask and where in the 0x50 byte buffer the bytes the call wrote end
// - the time with 8 and with 4 bytes before the end of the block, the info with 0x48 and with 0x44
//   bytes before the end (and the size 0x44), and the size block with 8 and with 4 bytes before it
// - the time, the info and the size block at address 0x10
// - last, a NULL time, a NULL info with a size block, an info with a NULL size block, and both NULL
//
// On a PS Vita TV on firmware 3.65 the system time lies between the wide times read around it. The
// info with size 0x48 and size word 0x48 gives 0 and writes 0x48 bytes. Size word 0x4C gives
// 0x8002000B and size word 0 gives 0, and neither writes anything. Size 0x4C gives 0x8002710B and
// writes nothing, size 0x44 gives 0 and writes 0x44 bytes, and size 0 gives 0 and writes nothing.
// The time 4 bytes before the end gives 0x80022005 and still changes the 4 mapped bytes. The info
// right at the end works, and the size block 4 bytes before the end gives 0x80022005. Address 0x10
// gives 0x80022005 for each. A NULL time and a NULL info give 0x80020006, and a NULL size block
// gives 0x80022005.

#include <psp2/kernel/threadmgr.h>

#include "block_past_end.h"
#include "syscalls.h"
#include "test.h"

#define MARKER 0xA5
#define OTHER_MARKER 0x5A
#define INFO_SIZE 0x48
#define BUFFER_SIZE 0x50

static const void *const unmapped = (const void *)0x10;

// A buffer of BUFFER_SIZE bytes of marker, with the size word set
static void prepare(unsigned char *buffer, SceUInt32 inner_size) {
    for (int i = 0; i < BUFFER_SIZE; i++)
        buffer[i] = MARKER;
    *(SceUInt32 *)buffer = inner_size;
}

// The end of the bytes after the size word a call wrote, from a run over MARKER and one over
// OTHER_MARKER, so a byte it writes counts even when its value equals one of them
static int written_end(const unsigned char *first, const unsigned char *second, int len) {
    int end = 0;
    for (int i = 4; i < len; i++) {
        if (first[i] != MARKER || second[i] != OTHER_MARKER)
            end = i + 1;
    }
    return end;
}

// Calls the info syscall on the buffer twice and prints the result and where the bytes it wrote end
static void info_case(const char *name, SceUInt32 inner_size, SceUInt32 block_size) {
    unsigned char first[BUFFER_SIZE];
    unsigned char second[BUFFER_SIZE];
    const SystemInfoSizeBlock block = { block_size, 0 };
    prepare(first, inner_size);
    const int result = syscall_get_system_info(first, &block);
    for (int i = 0; i < BUFFER_SIZE; i++)
        second[i] = OTHER_MARKER;
    *(SceUInt32 *)second = inner_size;
    syscall_get_system_info(second, &block);
    PRINTF(result, "%s", name);
    PRINTF(*(SceUInt32 *)first, "%s: the size word after", name);
    PRINTF(((SceUInt32 *)first)[1], "%s: the active CPU mask", name);
    PRINTF(written_end(first, second, BUFFER_SIZE), "%s: where the bytes it wrote end", name);
}

int main(void) {
    const int found = past_end_open();
    if (found <= 0) {
        if (found == 0)
            test_skip("no block has 64 KiB in no block after it");
        else
            test_exit();
        return 0;
    }

    SceUInt64 time = 0, second = 0;
    const SceUInt64 before = sceKernelGetSystemTimeWide();
    PRINT("get the system time", syscall_get_system_time(&time));
    const SceUInt64 after = sceKernelGetSystemTimeWide();
    PRINTF(time >= before, "the system time is not before the wide time read before");
    PRINTF(time <= after, "the system time is not after the wide time read after");
    PRINT("get the system time again", syscall_get_system_time(&second));
    PRINTF(second >= time, "the second system time is not before the first");

    info_case("info of size 0x48, size word 0x48", INFO_SIZE, INFO_SIZE);
    info_case("info of size 0x48, size word 0x4C", 0x4C, INFO_SIZE);
    info_case("info of size 0x48, size word 0", 0, INFO_SIZE);
    info_case("info of size 0x4C, size word 0x48", INFO_SIZE, 0x4C);
    info_case("info of size 0x44, size word 0x48", INFO_SIZE, 0x44);
    info_case("info of size 0, size word 0x48", INFO_SIZE, 0);

    // The time and the size block at the end of the block
    for (int back = 8; back >= 4; back -= 4) {
        past_end_fill(MARKER);
        SceUInt64 *const out = (SceUInt64 *)(past_end_end() - back);
        PRINTF(syscall_get_system_time(out), "time with %d bytes before the end", back);
        PRINTF(past_end_changed_count(out, back, MARKER) != 0, "time with %d bytes before the end: it wrote", back);
    }
    for (int back = INFO_SIZE; back >= 0x44; back -= 4) {
        unsigned char *const out = (unsigned char *)past_end_end() - back;
        const SystemInfoSizeBlock block = { (SceUInt32)back, 0 };
        // The call runs twice over two fills, so a byte it writes counts even when it equals one fill
        static unsigned char first[INFO_SIZE];
        int result = 0;
        for (int pass = 0; pass < 2; pass++) {
            past_end_fill(pass ? OTHER_MARKER : MARKER);
            *(SceUInt32 *)out = INFO_SIZE;
            result = syscall_get_system_info(out, &block);
            if (pass == 0)
                sceClibMemcpy(first, out, back);
        }
        PRINTF(result, "info of size 0x%X with 0x%X bytes before the end", back, back);
        PRINTF(written_end(first, out, back), "info of size 0x%X with 0x%X bytes before the end: where the bytes it wrote end", back, back);
    }
    {
        past_end_fill(MARKER);
        unsigned char *const out = (unsigned char *)past_end_end() - INFO_SIZE;
        *(SceUInt32 *)out = INFO_SIZE;
        const SystemInfoSizeBlock block = { 0x44, 0 };
        PRINT("info of size 0x44 with 0x48 bytes before the end", syscall_get_system_info(out, &block));
    }
    {
        // A valid buffer, with the size block at the end of the block
        unsigned char buffer[BUFFER_SIZE];
        for (int back = 8; back >= 4; back -= 4) {
            past_end_fill(MARKER);
            prepare(buffer, INFO_SIZE);
            SceUInt32 *const block = (SceUInt32 *)(past_end_end() - back);
            *block = INFO_SIZE;
            PRINTF(syscall_get_system_info(buffer, (const SystemInfoSizeBlock *)block), "info with the size block %d bytes before the end", back);
        }
    }

    // Unmapped pointers
    {
        unsigned char buffer[BUFFER_SIZE];
        prepare(buffer, INFO_SIZE);
        const SystemInfoSizeBlock block = { INFO_SIZE, 0 };
        PRINT("time at an unmapped address", syscall_get_system_time((SceUInt64 *)unmapped));
        PRINT("info at an unmapped address", syscall_get_system_info((void *)unmapped, &block));
        PRINT("info with an unmapped size block", syscall_get_system_info(buffer, unmapped));
        PRINTF(past_end_changed_count(buffer + 4, BUFFER_SIZE - 4, MARKER), "info with an unmapped size block: the bytes it changed");

        // NULL pointers, last
        PRINT("time with no place to write", syscall_get_system_time(NULL));
        PRINT("info with no buffer", syscall_get_system_info(NULL, &block));
        PRINT("info with no size block", syscall_get_system_info(buffer, NULL));
        PRINT("info with neither", syscall_get_system_info(NULL, NULL));
    }

    past_end_close();
    test_exit();
    return 0;
}
