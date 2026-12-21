// The remote process time getter for the own process, read through pid 0 and through the real pid
// of the process. Cases: the remote time of pid 0 the own pid, and whether it agrees with pid 0
// within 10 ms the own pid after a 20 ms delay, and whether the time advances by at least the delay
// and by less than a second
//
// On a PS Vita TV on firmware 3.65 every call returns 0, the two times agree within 10 ms, and the
// time advances by at least the delay and by less than a second.
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"

// True if a and b are at most limit apart
static int close_to(SceInt64 a, SceInt64 b, SceInt64 limit) {
    const SceInt64 diff = a > b ? a - b : b - a;
    return diff <= limit;
}

int main(void) {
    // All the reads come before any print, since a print takes longer than the times differ by
    SceKernelSysClock zero_time = 0;
    const int ret_zero = sceKernelGetRemoteProcessTime(0, &zero_time);

    const SceUID self = sceKernelGetProcessId();
    SceKernelSysClock self_time = 0;
    const int ret_self = sceKernelGetRemoteProcessTime(self, &self_time);

    sceKernelDelayThread(20000);

    SceKernelSysClock later_time = 0;
    const int ret_later = sceKernelGetRemoteProcessTime(self, &later_time);

    PRINT("remote time of pid 0 returns 0", ret_zero);
    PRINT("own pid returns 0", ret_self);
    PRINT("own pid agrees with pid 0 within 10 ms", close_to((SceInt64)zero_time, (SceInt64)self_time, 10000));
    PRINT("own pid returns 0 after a delay", ret_later);
    PRINT("advances by at least a 20 ms delay", (SceInt64)later_time - (SceInt64)self_time >= 20000);
    PRINT("and by less than a second", (SceInt64)later_time - (SceInt64)self_time < 1000000);

    test_exit();
    return 0;
}
