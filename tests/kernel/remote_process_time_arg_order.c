// The order of the checks in sceKernelGetRemoteProcessTime. The cases:
// - the own process ID with a valid output: the return code, and whether the time lies between two
//   wide process times read before and after the call.
// - an event flag UID that was deleted, with a valid output and with a NULL output
// - the current thread UID as the ID, with a valid output and with a NULL output
// - the own process ID with a NULL output. It stays last, so a crash in it loses no other output.
//
// On a PS Vita TV on firmware 3.65 the own process ID returns 0 and a time between the two wide
// reads. The deleted event flag UID and the thread UID give 0x80029001 (INVALID_PID) with a valid
// output and with a NULL output. The own process ID with a NULL output gives 0x80022005
// (INVALID_MEMORY_ACCESS).
#include "test.h"

int main(void) {
    // The own process ID with a valid output, between two wide process time reads
    const SceUInt64 w1 = sceKernelGetProcessTimeWide();
    SceKernelSysClock t = 0;
    const int own_ret = sceKernelGetRemoteProcessTime(sceKernelGetProcessId(), &t);
    const SceUInt64 w2 = sceKernelGetProcessTimeWide();
    PRINT("own pid, valid out", own_ret);
    PRINT("remote time not before the first wide read", (SceUInt64)t >= w1);
    PRINT("remote time not after the second wide read", (SceUInt64)t <= w2);

    // An event flag UID that was deleted, with a valid output
    const SceUID flag = sceKernelCreateEventFlag("pid", 0, 0, NULL);
    PRINT("create an event flag", test_created(flag));
    PRINT("delete the event flag", sceKernelDeleteEventFlag(flag));
    PRINT("deleted event flag UID, valid out", sceKernelGetRemoteProcessTime(flag, &t));

    // The current thread UID as the ID, with a valid output
    PRINT("current thread UID as pid, valid out",
        sceKernelGetRemoteProcessTime(sceKernelGetThreadId(), &t));

    // NULL outputs last, so a crash in one of them loses no other output. The deleted UID and the
    // thread UID give the invalid pid error, which shows the ID is checked before the copy.
    PRINT("deleted event flag UID, NULL out", sceKernelGetRemoteProcessTime(flag, NULL));
    PRINT("current thread UID as pid, NULL out",
        sceKernelGetRemoteProcessTime(sceKernelGetThreadId(), NULL));

    // The own process ID with a NULL output. This is the copy error of the remote call itself,
    // not a repeat of the NULL output case in clocks.c, and it stays last of all.
    PRINT("own pid, NULL out", sceKernelGetRemoteProcessTime(sceKernelGetProcessId(), NULL));

    test_exit();
    return 0;
}
