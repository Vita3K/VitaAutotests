// sceKernelGetRandomNumber called again and again: whether each call gives new bytes. Ten calls of 0x40
// bytes and ten of 8 bytes each fill their own buffer, then the test prints how many pairs of buffers
// are the same and the fewest bytes that differ between any two of them. The values aren't printed.
//
// On a PS Vita TV on firmware 3.65 no two buffers are the same, and any two of them differ in more
// than half of their bytes.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/rng.h>

#include "test.h"

#define CALLS 10

static unsigned char buffers[CALLS][0x40];

// Fills each buffer with one call of size bytes, then prints the same pairs, and whether every pair
// differs in more than half of its bytes
static void repeat(int size) {
    for (int i = 0; i < CALLS; i++) {
        sceClibMemset(buffers[i], 0, sizeof(buffers[i]));
        if (sceKernelGetRandomNumber(buffers[i], size) != 0) {
            PRINTF(1, "size 0x%X: call %d failed", size, i);
            return;
        }
    }
    int same = 0;
    int fewest = size;
    for (int i = 0; i < CALLS; i++) {
        for (int j = i + 1; j < CALLS; j++) {
            int differ = 0;
            for (int k = 0; k < size; k++)
                differ += buffers[i][k] != buffers[j][k];
            same += differ == 0;
            if (differ < fewest)
                fewest = differ;
        }
    }
    PRINTF(same, "size 0x%X: pairs of calls that gave the same bytes", size);
    PRINTF(fewest * 2 > size, "size 0x%X: every pair differs in more than half of its bytes", size);
}

int main(void) {
    repeat(0x40);
    repeat(8);
    test_exit();
    return 0;
}
