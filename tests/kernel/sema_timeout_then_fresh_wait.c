// A semaphore wait with a 1 ms timeout that a signal from another thread meets around its deadline,
// then a fresh wait on the same semaphore with a 5 s timeout, over 400 rounds. Each round:
// - the waiter waits with the 1 ms timeout, while a second thread signals the semaphore once after
//   a delay from 0.8 ms to 1.2 ms, which changes from round to round
// - the waiter records the result and waits again with the 5 s timeout
// - once the signal and the first result are in, the main thread signals once more if the first
//   wait took the signal, so the second wait always has one count to take
// - the main thread waits for the end of the round and polls the semaphore empty
// The second wait ends only by a count, so an early WAIT_TIMEOUT means the first wait's timeout
// ended the fresh wait. Only counts that don't depend on timing are printed: the first waits that
// ended with neither 0 nor WAIT_TIMEOUT, the second waits that ended with 0, the second waits that
// ended with WAIT_TIMEOUT, and the second waits that ended with anything else.
//
// On a PS Vita TV on firmware 3.65 every second wait ends with 0.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define ROUNDS 400
#define SHORT_US 1000
#define LONG_US 5000000
#define WAIT_TIMEOUT ((int)0x80028005)

static SceUID sema;
static SceUID waiter_go;
static SceUID signaller_go;
static SceUID first_done;
static SceUID signal_done;
static SceUID round_done;
static volatile int first_result;
static volatile int second_result;

static int waiter(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    for (int i = 0; i < ROUNDS; i++) {
        sceKernelWaitSema(waiter_go, 1, NULL);
        SceUInt32 timeout = SHORT_US;
        first_result = sceKernelWaitSema(sema, 1, &timeout);
        sceKernelSignalSema(first_done, 1);
        timeout = LONG_US;
        second_result = sceKernelWaitSema(sema, 1, &timeout);
        sceKernelSignalSema(round_done, 1);
    }
    return 0;
}

static int signaller(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    for (int i = 0; i < ROUNDS; i++) {
        sceKernelWaitSema(signaller_go, 1, NULL);
        sceKernelDelayThread(800 + (i % 9) * 50);
        sceKernelSignalSema(sema, 1);
        sceKernelSignalSema(signal_done, 1);
    }
    return 0;
}

int main(void) {
    sema = sceKernelCreateSema("target", 0, 0, 2, NULL);
    waiter_go = sceKernelCreateSema("waiter go", 0, 0, 1, NULL);
    signaller_go = sceKernelCreateSema("signaller go", 0, 0, 1, NULL);
    first_done = sceKernelCreateSema("first done", 0, 0, 1, NULL);
    signal_done = sceKernelCreateSema("signal done", 0, 0, 1, NULL);
    round_done = sceKernelCreateSema("round done", 0, 0, 1, NULL);
    const SceUID waiter_thread = test_start_thread(waiter);
    const SceUID signaller_thread = test_start_thread(signaller);

    int first_other = 0;
    int second_ok = 0;
    int second_timeout = 0;
    int second_other = 0;
    for (int i = 0; i < ROUNDS; i++) {
        sceKernelSignalSema(waiter_go, 1);
        sceKernelSignalSema(signaller_go, 1);
        sceKernelWaitSema(signal_done, 1, NULL);
        sceKernelWaitSema(first_done, 1, NULL);
        const int first = first_result;
        if (first == 0)
            sceKernelSignalSema(sema, 1);
        else if (first != WAIT_TIMEOUT)
            first_other++;
        sceKernelWaitSema(round_done, 1, NULL);
        const int second = second_result;
        if (second == 0)
            second_ok++;
        else if (second == WAIT_TIMEOUT)
            second_timeout++;
        else
            second_other++;
        while (sceKernelPollSema(sema, 1) == 0) {
        }
    }

    test_join_thread(waiter_thread);
    test_join_thread(signaller_thread);
    PRINT("first waits that ended with neither 0 nor WAIT_TIMEOUT", first_other);
    PRINT("second waits that ended with 0", second_ok);
    PRINT("second waits that ended with WAIT_TIMEOUT", second_timeout);
    PRINT("second waits that ended with something else", second_other);

    sceKernelDeleteSema(sema);
    sceKernelDeleteSema(waiter_go);
    sceKernelDeleteSema(signaller_go);
    sceKernelDeleteSema(first_done);
    sceKernelDeleteSema(signal_done);
    sceKernelDeleteSema(round_done);
    test_exit();
    return 0;
}
