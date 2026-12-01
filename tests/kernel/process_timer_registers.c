// The process timer registers, whose address the syscall _sceKernelGetTimer5Reg gives and which
// libkernel reads for the process time. The test prints the syscall result and whether the address
// isn't 0, and only for an address that isn't 0, whether the register's count rises by 9 to 100 ms
// across a 10 ms delay and whether the count minus sceKernelGetProcessTimeWide stays the same.
// Separately it prints whether sceKernelGetProcessTimeWide rises by 9 to 100 ms across a second
// 10 ms delay. Every value is taken before the first print.
//
// On a PS Vita TV on firmware 3.65 the syscall gives 0 and an address that isn't 0. The count rises
// by 9 to 100 ms across the delay and follows the process time within 1 ms, and so does
// sceKernelGetProcessTimeWide.
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include "syscalls.h"
#include "test.h"

struct timer_registers {
    volatile SceUInt32 count_low;
    volatile SceUInt32 count_high;
};

static SceUInt64 read_count(const struct timer_registers *registers) {
    SceUInt32 high, low, next_high;
    do {
        high = registers->count_high;
        low = registers->count_low;
        next_high = registers->count_high;
    } while (high != next_high);
    return ((SceUInt64)high << 32) | low;
}

int main(void) {
    void *address = NULL;
    const int result = syscall_get_timer5_reg(&address);

    // Every value is taken before anything is printed, and each delay is timed on its own
    int count_rise_ok = 0, count_follows_time = 0;
    if (address) {
        const struct timer_registers *registers = address;
        const SceUInt64 count_before = read_count(registers);
        const SceUInt64 time_at = sceKernelGetProcessTimeWide();
        sceKernelDelayThread(10000);
        const SceUInt64 count_after = read_count(registers);
        const SceUInt64 time_after = sceKernelGetProcessTimeWide();
        const SceUInt64 rise = count_after - count_before;
        count_rise_ok = rise >= 9000 && rise <= 100000;
        const long long drift = (long long)(count_after - time_after) - (long long)(count_before - time_at);
        count_follows_time = drift > -1000 && drift < 1000;
    }
    const SceUInt64 time_before = sceKernelGetProcessTimeWide();
    sceKernelDelayThread(10000);
    const SceUInt64 time_rise = sceKernelGetProcessTimeWide() - time_before;

    PRINT("get the timer registers", result);
    PRINT("the address isn't 0", address != NULL);
    if (address) {
        PRINT("the count rises by 9 to 100 ms across a 10 ms delay", count_rise_ok);
        PRINT("the count minus the process time stays within 1 ms", count_follows_time);
    }
    PRINT("the process time rises by 9 to 100 ms across a 10 ms delay", time_rise >= 9000 && time_rise <= 100000);
    test_exit();
    return 0;
}
