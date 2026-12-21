// What sceKernelGetAllowedSdkVersionOnSystem returns and whether it stays the same between calls.
// The cases:
// - whether the first call returns a nonzero value
// - whether the first call avoids the error value 0xFFFFFFFF
// - whether the low 12 bits of that first value are all set
// - whether a second call returns the same value as the first
//
// On a PS Vita TV on firmware 3.65 the value is nonzero, its low 12 bits are all set, and a second
// call returns the same value.
#include <psp2/kernel/modulemgr.h>

#include "test.h"

int main(void) {
    const SceUInt32 v1 = sceKernelGetAllowedSdkVersionOnSystem();
    PRINT("first call value is nonzero", v1 != 0);
    PRINT("first call value differs from 0xFFFFFFFF", v1 != 0xFFFFFFFFu);
    PRINT("first call low 12 bits all set", (v1 & 0xFFF) == 0xFFF);

    const SceUInt32 v2 = sceKernelGetAllowedSdkVersionOnSystem();
    PRINT("second call matches the first", v2 == v1);

    test_exit();
    return 0;
}
