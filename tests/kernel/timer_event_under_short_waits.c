// A one shot timer event while four threads loop 50 us timed waits, over 10 rounds. Two loopers
// wait with sceKernelWaitSema on a semaphore that is never signaled and two with
// sceKernelDelayThread, until the main thread tells them to stop. Each round runs on a fresh timer
// with a one shot set event of 500 ms, and the main thread waits for its event with a 3 s timeout.
// The test prints the rounds whose wait returned 0, the rounds whose event came after 250 ms and
// under 1 s from the start, whether every looper did at least one wait, and whether every semaphore
// wait of the loopers ended with WAIT_TIMEOUT.
//
// On a PS Vita TV on firmware 3.65 every round's event comes between 250 ms and 1 s, every looper
// waits, and every semaphore wait times out.
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define ROUNDS 10
#define LOOPERS 4
#define SHORT_US 50
#define EVENT_US 500000
#define WAIT_TIMEOUT ((int)0x80028005)

static SceUID never;
static volatile int stop;
static volatile int waits[LOOPERS];
static volatile int other_results;

static int looper(SceSize args, void *argp) {
    (void)args;
    const int index = *(int *)argp;
    while (!stop) {
        if (index % 2 == 0) {
            SceUInt32 timeout = SHORT_US;
            if (sceKernelWaitSema(never, 1, &timeout) != WAIT_TIMEOUT)
                other_results = 1;
        } else {
            sceKernelDelayThread(SHORT_US);
        }
        waits[index]++;
    }
    return 0;
}

int main(void) {
    never = sceKernelCreateSema("never", 0, 0, 1, NULL);
    SceUID threads[LOOPERS];
    for (int i = 0; i < LOOPERS; i++)
        threads[i] = test_start_thread_arg(looper, i);

    int fired = 0;
    int in_time = 0;
    for (int i = 0; i < ROUNDS; i++) {
        const SceUID timer = sceKernelCreateTimer("due", EVENT_ATTR_MANUAL_RESET, NULL);
        SceUInt64 interval = EVENT_US;
        sceKernelSetTimerEvent(timer, TIMER_TYPE_SET_EVENT, &interval, 0);
        SceUInt32 result = 0;
        SceUInt64 user_data = 0;
        SceUInt32 timeout = 3000000;
        const SceUInt64 before = sceKernelGetProcessTimeWide();
        sceKernelStartTimer(timer);
        const int wait = sceKernelWaitEvent(timer, EVENT_TIMER, &result, &user_data, &timeout);
        const SceUInt64 took = sceKernelGetProcessTimeWide() - before;
        if (wait == 0)
            fired++;
        if (wait == 0 && took > 250000 && took < 1000000)
            in_time++;
        sceKernelStopTimer(timer);
        sceKernelDeleteTimer(timer);
    }

    stop = 1;
    int every_looper_waited = 1;
    for (int i = 0; i < LOOPERS; i++) {
        test_join_thread(threads[i]);
        if (waits[i] == 0)
            every_looper_waited = 0;
    }
    PRINT("rounds whose wait for the event returned 0", fired);
    PRINT("rounds whose event came after 250 ms and under 1 s", in_time);
    PRINT("every looper did at least one wait", every_looper_waited);
    PRINT("every semaphore wait of the loopers ended with WAIT_TIMEOUT", !other_results);

    sceKernelDeleteSema(never);
    test_exit();
    return 0;
}
