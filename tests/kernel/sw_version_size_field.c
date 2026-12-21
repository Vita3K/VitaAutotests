// The size field that sceKernelGetSystemSwVersion checks in its info struct. The cases:
// - every size from 0 to 4095 given in the first word of a 4 KiB buffer: the count of sizes the
//   call accepts
// - a size of 0: the error the call returns
// - a size of 0xFFFFFFFF: the error the call returns
// - a size of 0 with the rest of the buffer filled: whether the bytes past the size word are
//   still untouched after the call
// The buffer is refilled before each call in the first case.
//
// On a PS Vita TV on firmware 3.65 exactly one size is accepted. A size of 0 and a size of
// 0xFFFFFFFF give 0x80020005 (INVALID_ARGUMENT), and a refused call leaves the bytes past the size
// word untouched.
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdint.h>
#include <string.h>

#include "test.h"
#include "threadmgr_extra.h"

#define BUF_SIZE 4096

static uint8_t buf[BUF_SIZE];

// Fills buf with 0xAA and sets its first word to size
static void fill_buf(uint32_t size) {
    memset(buf, 0xAA, sizeof(buf));
    memcpy(buf, &size, sizeof(size));
}

// Returns whether every byte of buf from index start to the end is still 0xAA
static int rest_untouched(int start) {
    for (int i = start; i < BUF_SIZE; i++) {
        if (buf[i] != 0xAA)
            return 0;
    }
    return 1;
}

int main(void) {
    // The first case, every size from 0 to 4095
    int accepted = 0;
    for (uint32_t s = 0; s < BUF_SIZE; s++) {
        fill_buf(s);
        if (sceKernelGetSystemSwVersion((SceKernelSystemSwVersion *)buf) == 0)
            accepted++;
    }
    PRINT("count of sizes the call accepts", accepted);

    // A size of 0
    fill_buf(0);
    PRINTF(sceKernelGetSystemSwVersion((SceKernelSystemSwVersion *)buf), "return for size 0");

    // A size of 0xFFFFFFFF
    fill_buf(0xFFFFFFFF);
    PRINTF(sceKernelGetSystemSwVersion((SceKernelSystemSwVersion *)buf), "return for size 0xFFFFFFFF");

    // A size of 0, then whether the bytes past the size word are untouched
    fill_buf(0);
    sceKernelGetSystemSwVersion((SceKernelSystemSwVersion *)buf);
    PRINT("bytes after the size word untouched", rest_untouched(4));

    test_exit();
    return 0;
}
