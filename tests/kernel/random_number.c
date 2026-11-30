// sceKernelGetRandomNumber: which sizes and buffers it refuses, what it writes
// and what it leaves alone. The values themselves aren't printed, a test only
// prints how many bytes changed. The cases:
// - sizes of 0x40, 0x10 and 8 with a buffer, which bytes the call wrote
// - a size of 0x41 and of 0x1000 with a buffer, which write nothing
// - a size of 0 with a buffer
// - a NULL buffer with a size of 8, of 0x41 and of 0
// - an unmapped buffer address with a size of 8
//
// On a PS Vita TV on firmware 3.65 a size of 0x40 gives 0 and fills all 0x40
// bytes, a size of 8 gives 0 and fills only 8. Any size above 0x40 with a
// buffer gives 0x8002710B before the buffer is touched. A NULL buffer gives
// 0x80010016 for every size, and the unmapped address gives 0x80022005. The
// result of a size of 0 is not known.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/rng.h>

#include "test.h"

#define GUARD 16
#define MAX_SIZE 0x1000

static struct {
    unsigned char before[GUARD];
    unsigned char data[MAX_SIZE];
    unsigned char after[GUARD];
} buf;

// Fills the whole area with value, calls with a buffer of size bytes and prints
// the result, how many bytes within the size changed and whether anything
// around the size changed
static void probe(const char *name, int size, unsigned char fill) {
    sceClibMemset(&buf, fill, sizeof(buf));
    const int result = sceKernelGetRandomNumber(buf.data, size);
    int changed = 0;
    int outside_changed = 0;
    for (int i = 0; i < GUARD; i++)
        outside_changed |= buf.before[i] != fill;
    for (int i = 0; i < MAX_SIZE; i++) {
        if (buf.data[i] != fill) {
            if (i < size)
                changed++;
            else
                outside_changed = 1;
        }
    }
    for (int i = 0; i < GUARD; i++)
        outside_changed |= buf.after[i] != fill;
    PRINTF(result, "%s", name);
    // Random bytes equal the fill 1 time in 256, so half of them or more changed
    // is the test
    PRINTF(size > 0 && changed >= size / 2, "%s: at least half of the bytes changed", name);
    PRINTF(changed == 0, "%s: no byte changed", name);
    PRINTF(outside_changed, "%s: a byte outside the size changed", name);
}

int main(void) {
    probe("size 0x40", 0x40, 0x00);
    probe("size 0x40 over 0xFF", 0x40, 0xFF);
    probe("size 8", 8, 0x00);
    probe("size 0x10", 0x10, 0xFF);
    probe("size 0x41", 0x41, 0x00);
    probe("size 0x1000", MAX_SIZE, 0x00);
    probe("size 0", 0, 0x00);

    PRINT("NULL buffer, size 8", sceKernelGetRandomNumber(NULL, 8));
    PRINT("NULL buffer, size 0x41", sceKernelGetRandomNumber(NULL, 0x41));
    PRINT("NULL buffer, size 0", sceKernelGetRandomNumber(NULL, 0));

    // Last, in case it crashes
    PRINT("unmapped buffer, size 8", sceKernelGetRandomNumber((void *)1, 8));

    test_exit();
    return 0;
}
