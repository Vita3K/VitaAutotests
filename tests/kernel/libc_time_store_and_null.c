// The libc time call, sceKernelLibcTime, with a pointer and with a NULL pointer. The cases, in this
// order:
// - a time call with a pointer, then the stored value against the returned value
// - a time call with a NULL pointer, then a check that the result is not -1
//
// The times themselves are not printed, since they depend on the clock, only the comparisons.
//
// On a PS Vita TV on firmware 3.65 the stored time equals the returned time, and the call with a
// NULL pointer returns a time that is not -1.
#include <psp2/kernel/processmgr.h>

#include "test.h"

int main(void) {
    SceKernelTime t = 0x12345678;
    const SceKernelTime r = sceKernelLibcTime(&t);
    PRINT("the stored time equals the returned time", t == r);

    PRINT("the time with a NULL pointer is not -1", sceKernelLibcTime(NULL) != (SceKernelTime)-1);

    test_exit();
    return 0;
}
