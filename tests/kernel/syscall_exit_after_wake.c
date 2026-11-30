// Whether a call that readied a better thread, or one that readied nothing, lets a thread of the
// same priority that is READY behind the caller run before the caller's next statement. The thread
// S at 0x70 and the thread R at 0x70 are pinned to core 0, and the thread H at 0x60 is pinned to
// core 0 too. The main thread, on core 1, starts H, waits until it waits on a semaphore, starts R,
// waits until it waits on another one, and starts S. S records 0, signals R's semaphore, so R is
// READY behind S, and spins without syscalls until R has run or for a fixed number of loops. Then S
// makes the call of the case, records 1, makes 1000 calls that don't wait (sceKernelGetThreadId and
// sceKernelPollSema on an empty semaphore), records 2 and waits for R. R records 3 when it runs and
// signals S. Cases:
// - sceKernelSignalSema on the semaphore H waits on, so H wakes at once, runs on core 0 and waits
//   again
// - sceKernelDelayThread(0)
// - sceKernelDelayThreadCB(0)
//
// Each case prints the result of the call, how many times H woke and the steps in the order they
// were recorded.
//
// On a PS Vita TV on firmware 3.65 R doesn't run before S blocks in any case, so the steps are
// 0 1 2 3. The signal runs H inside the call and S resumes ahead of R, a call that readies nothing
// never gives up the core, and the calls that don't wait after a wake don't either. The signal
// gives 0 and H wakes once. Both delays of 0 are refused with 0x80020005 and don't give up the core.
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define S_PRIORITY 0x70
#define H_PRIORITY 0x60
#define MAX_STEPS 8
#define POLLS 1000
// Loops of the spin at most, enough for a woken thread to run on another core before the call
#define SPINS 20000000

typedef enum Call { SIGNAL_WAKES_BETTER, DELAY_ZERO, DELAY_ZERO_CB, CALL_COUNT } Call;

static const char *const call_names[CALL_COUNT] = {
    "sceKernelSignalSema that wakes a better thread",
    "sceKernelDelayThread(0)",
    "sceKernelDelayThreadCB(0)",
};

static SceUID r_sema, h_sema, done_sema, empty_sema;
static volatile int r_ran, h_quit, h_woke, call_result;
static int step_count, steps[MAX_STEPS];

static void record(int step) {
    const int i = __atomic_fetch_add(&step_count, 1, __ATOMIC_SEQ_CST);
    if (i < MAX_STEPS)
        steps[i] = step;
}

// Waits on h_sema and counts the wakes
static int h_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    while (!h_quit) {
        SceUInt timeout = 3 * TEST_WAIT_US;
        if (sceKernelWaitSema(h_sema, 1, &timeout) == 0 && !h_quit)
            h_woke++;
    }
    return 0;
}

// Waits until S signals it, records 3, then signals S
static int r_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    SceUInt timeout = 2 * TEST_WAIT_US;
    sceKernelWaitSema(r_sema, 1, &timeout);
    record(3);
    r_ran = 1;
    sceKernelSignalSema(done_sema, 1);
    return 0;
}

static int s_entry(SceSize args, void *argp) {
    (void)args;
    const Call call = *(const Call *)argp;
    record(0);
    sceKernelSignalSema(r_sema, 1);
    for (volatile int n = 0; n < SPINS && !r_ran; n++)
        ;
    switch (call) {
    case SIGNAL_WAKES_BETTER: call_result = sceKernelSignalSema(h_sema, 1); break;
    case DELAY_ZERO: call_result = sceKernelDelayThread(0); break;
    default: call_result = sceKernelDelayThreadCB(0); break;
    }
    record(1);
    for (int i = 0; i < POLLS; i++) {
        sceKernelGetThreadId();
        sceKernelPollSema(empty_sema, 1);
    }
    record(2);
    SceUInt timeout = TEST_WAIT_US;
    sceKernelWaitSema(done_sema, 1, &timeout);
    return 0;
}

static void join(SceUID thread) {
    SceUInt timeout = 3 * TEST_WAIT_US;
    sceKernelWaitThreadEnd(thread, NULL, &timeout);
    sceKernelDeleteThread(thread);
}

static void run_case(Call call) {
    step_count = r_ran = h_quit = h_woke = 0;
    call_result = -1;
    for (int i = 0; i < MAX_STEPS; i++)
        steps[i] = -1;
    r_sema = sceKernelCreateSema("r", 0, 0, 1, NULL);
    h_sema = sceKernelCreateSema("h", 0, 0, 1, NULL);
    done_sema = sceKernelCreateSema("done", 0, 0, 1, NULL);
    empty_sema = sceKernelCreateSema("empty", 0, 0, 1, NULL);
    const SceUID h = sceKernelCreateThread("h", h_entry, H_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    const SceUID r = sceKernelCreateThread("r", r_entry, S_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    const SceUID s = sceKernelCreateThread("s", s_entry, S_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(h, 0, NULL);
    TEST_WAIT_FOR(test_in_wait(h, WAIT_TYPE_SEMA, h_sema));
    sceKernelStartThread(r, 0, NULL);
    TEST_WAIT_FOR(test_in_wait(r, WAIT_TYPE_SEMA, r_sema));
    sceKernelStartThread(s, sizeof(call), &call);

    // Joined first, so every record the threads made is complete
    join(s);
    join(r);
    const int woke = h_woke;
    h_quit = 1;
    sceKernelSignalSema(h_sema, 1);
    join(h);
    sceKernelDeleteSema(empty_sema);
    sceKernelDeleteSema(done_sema);
    sceKernelDeleteSema(h_sema);
    sceKernelDeleteSema(r_sema);

    const int count = step_count < MAX_STEPS ? step_count : MAX_STEPS;
    PRINTF(call_result, "%s: the call", call_names[call]);
    PRINTF(woke, "%s: H woke", call_names[call]);
    PRINTF(step_count, "%s: steps recorded", call_names[call]);
    for (int i = 0; i < count; i++)
        PRINTF(steps[i], "%s: step %d", call_names[call], i);
}

int main(void) {
    const int orig_mask = sceKernelGetThreadCpuAffinityMask(0);
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_1);
    TEST_WAIT_FOR(sceKernelGetCpuId() == 1);
    for (int c = 0; c < CALL_COUNT; c++)
        run_case((Call)c);
    sceKernelChangeThreadCpuAffinityMask(0, orig_mask);
    test_exit();
    return 0;
}
