// RTC clock calls given an address that no memory block maps for the app. The address is the base
// of a 64 KiB USER_RW block freed right before the call, which is then in no block, as the test
// checks first with sceKernelFindMemBlockByAddr. Nothing that could make a block runs between the
// free and the call. The cases:
// - the four clock reads with the output there: sceRtcGetCurrentTick,
//   sceRtcGetCurrentNetworkTick, sceRtcGetCurrentClock and sceRtcGetCurrentClockLocalTime
// - sceRtcConvertUtcToLocalTime and sceRtcConvertLocalTimeToUtc with the output there, and with the
//   input there and an output that is set to a marker, which is printed after to show whether the
//   call wrote it
// The user library passes the pointers straight to the system calls without reading them.
//
// On a PS Vita TV on firmware 3.65 the freed block's base is in no block (0x80022007, VA2PA_FAULT),
// and every call here fails with 0x80022005 (INVALID_MEMORY_ACCESS). A convert with the input there
// leaves the output as it was.
#include <psp2/kernel/sysmem.h>
#include <psp2/rtc.h>

#include "test.h"

#define KIB 0x400
#define MARKER 0x123456789ABCDEF0ULL

// Allocates a block and frees it, and returns its base, which is in no block until the next
// allocation
static void *unmapped(void) {
    const SceUID block
        = sceKernelAllocMemBlock("unmapped rtc", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 64 * KIB, NULL);
    void *base = NULL;
    sceKernelGetMemBlockBase(block, &base);
    sceKernelFreeMemBlock(block);
    return base;
}

int main(void) {
    PRINT("find the base of a freed block", sceKernelFindMemBlockByAddr(unmapped(), 0));

    PRINT("current tick there", sceRtcGetCurrentTick(unmapped()));
    PRINT("current network tick there", sceRtcGetCurrentNetworkTick(unmapped()));
    PRINT("current clock there", sceRtcGetCurrentClock(unmapped(), 0));
    PRINT("current clock in local time there", sceRtcGetCurrentClockLocalTime(unmapped()));

    SceRtcTick tick = { .tick = 1000000ULL * 3600 * 24 * 365 * 2000 };
    SceRtcTick out = { .tick = MARKER };
    PRINT("convert to local time, the output there", sceRtcConvertUtcToLocalTime(&tick, unmapped()));
    PRINT("convert to utc, the output there", sceRtcConvertLocalTimeToUtc(&tick, unmapped()));

    PRINT("convert to local time, the input there",
        sceRtcConvertUtcToLocalTime(unmapped(), &out));
    PRINT("convert to local time, the input there: the output kept", out.tick == MARKER);
    out.tick = MARKER;
    PRINT("convert to utc, the input there", sceRtcConvertLocalTimeToUtc(unmapped(), &out));
    PRINT("convert to utc, the input there: the output kept", out.tick == MARKER);

    test_exit();
    return 0;
}
