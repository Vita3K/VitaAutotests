// The _089 forms of sceKernelWaitThreadEnd, sceKernelWaitThreadEndCB, sceKernelOpenMutex and
// sceKernelCloseMutex, next to the plain calls. Each wait call is made with thread 0, with an
// unknown thread, on a thread that ended with the status 0x42 and on a thread that is still alive,
// with a timeout that runs out. The mutex calls open an openable mutex by its name, close the
// opened UID and the creating UID, close the opened UID a second time, open an unknown name and a
// NULL name, and open the name with one form and close the UID with the other.
//
// On a PS Vita TV on firmware 3.65 every _089 call gives the result of the plain call. Thread 0
// gives 0x80028022 and leaves the status alone, an unknown thread gives 0x80028021, the ended thread
// gives 0 with its status 0x42, and the live thread gives 0x80028005 with no status and the timeout
// word at 0. Opening the mutex gives a new UID, closing the opened UID gives 0, closing it again or
// closing the creating UID gives 0x80028141, an unknown name gives 0x8002450A, a NULL name gives
// 0x80020006, and a UID opened by one form closes with the other.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define UNKNOWN_THREAD 0x12345
#define STATUS_UNSET ((SceInt32)0xEEEE)

typedef SceInt32 (*WaitEnd)(SceUID thid, SceInt32 *stat, SceUInt32 *timeout);

static SceUID gate;

static int ended_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0x42;
}

static int live_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt32 timeout = 3 * TEST_WAIT_US;
    sceKernelWaitSema(gate, 1, &timeout);
    return 0x43;
}

static void wait_cases(const char *name, WaitEnd wait) {
    SceInt32 status = STATUS_UNSET;
    const SceInt32 zero = wait(0, &status, NULL);
    const SceInt32 zero_status = status;

    status = STATUS_UNSET;
    const SceInt32 unknown = wait(UNKNOWN_THREAD, &status, NULL);
    const SceInt32 unknown_status = status;

    const SceUID ended = sceKernelCreateThread("ended", ended_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, 0, NULL);
    sceKernelStartThread(ended, 0, NULL);
    SceUInt32 end_timeout = TEST_WAIT_US;
    sceKernelWaitThreadEnd(ended, NULL, &end_timeout);
    status = STATUS_UNSET;
    const SceInt32 ended_result = wait(ended, &status, NULL);
    const SceInt32 ended_status = status;
    sceKernelDeleteThread(ended);

    const SceUID live = sceKernelCreateThread("live", live_entry, SCE_KERNEL_DEFAULT_PRIORITY_USER, 0x4000, 0, 0, NULL);
    sceKernelStartThread(live, 0, NULL);
    status = STATUS_UNSET;
    SceUInt32 timeout = 100000;
    const SceInt32 live_result = wait(live, &status, &timeout);
    const SceInt32 live_status = status;
    const SceUInt32 live_timeout = timeout;
    sceKernelSignalSema(gate, 1);
    test_join_thread(live);

    PRINTF(zero, "%s: thread 0", name);
    PRINTF(zero_status == STATUS_UNSET, "%s: thread 0 leaves the status alone", name);
    PRINTF(unknown, "%s: an unknown thread", name);
    PRINTF(unknown_status == STATUS_UNSET, "%s: an unknown thread leaves the status alone", name);
    PRINTF(ended_result, "%s: a thread that ended", name);
    PRINTF(ended_status, "%s: its status", name);
    PRINTF(live_result, "%s: a live thread with a timeout", name);
    PRINTF(live_status == STATUS_UNSET, "%s: it leaves the status alone", name);
    PRINTF(live_timeout, "%s: the timeout word after", name);
}

int main(void) {
    gate = sceKernelCreateSema("gate", 0, 0, 1, NULL);

    wait_cases("WaitThreadEnd", sceKernelWaitThreadEnd);
    wait_cases("WaitThreadEnd_089", sceKernelWaitThreadEnd_089);
    wait_cases("WaitThreadEndCB", sceKernelWaitThreadEndCB);
    wait_cases("WaitThreadEndCB_089", sceKernelWaitThreadEndCB_089);

    sceKernelDeleteSema(gate);

    // The mutex calls, everything read first and printed after
    const SceUID mutex = sceKernelCreateMutex("mutex089", SCE_KERNEL_ATTR_OPENABLE, 0, NULL);
    const SceUID opened_089 = sceKernelOpenMutex_089("mutex089");
    const SceUID opened_plain = sceKernelOpenMutex("mutex089");
    const SceUID other = sceKernelOpenMutex_089("mutex089");
    const SceInt32 unknown_name = sceKernelOpenMutex_089("no such mutex");
    const SceInt32 null_name = sceKernelOpenMutex_089(NULL);
    const SceInt32 plain_unknown = sceKernelOpenMutex("no such mutex");
    const SceInt32 plain_null = sceKernelOpenMutex(NULL);
    const SceInt32 close_creating = sceKernelCloseMutex_089(mutex);
    const SceInt32 close_opened = sceKernelCloseMutex_089(opened_089);
    const SceInt32 close_again = sceKernelCloseMutex_089(opened_089);
    const SceInt32 plain_again = sceKernelCloseMutex(opened_089);
    const SceInt32 plain_closes_089 = sceKernelCloseMutex(other);
    const SceInt32 close_089_plain = sceKernelCloseMutex_089(opened_plain);
    const SceInt32 delete_result = sceKernelDeleteMutex(mutex);

    PRINT("create the openable mutex", test_created(mutex));
    PRINT("OpenMutex_089", test_created(opened_089));
    PRINT("OpenMutex", test_created(opened_plain));
    PRINT("OpenMutex_089 again", test_created(other));
    PRINT("OpenMutex_089 of an unknown name", unknown_name);
    PRINT("OpenMutex of an unknown name", plain_unknown);
    PRINT("OpenMutex_089 of a NULL name", null_name);
    PRINT("OpenMutex of a NULL name", plain_null);
    PRINT("CloseMutex_089 of the creating UID", close_creating);
    PRINT("CloseMutex_089 of an opened UID", close_opened);
    PRINT("CloseMutex_089 of it again", close_again);
    PRINT("CloseMutex of it again", plain_again);
    PRINT("CloseMutex of a UID that OpenMutex_089 opened", plain_closes_089);
    PRINT("CloseMutex_089 of a UID that OpenMutex opened", close_089_plain);
    PRINT("delete the creating UID", delete_result);

    test_exit();
    return 0;
}
