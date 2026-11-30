// What d0 to d31 hold in a thread after the call that woke a higher priority thread on its own
// core, for the kinds of waits that waker_vfp_fill leaves out. T loads markers in all of them and
// makes the call, and each wait is in its own thread at 0x60 on core 0, where T runs at 0x80. Each
// of H1 to H5 blocks again at once after a wake. One asm block in T loads the markers, calls the
// import and stores the registers again. The cases are:
// - a semaphore signal that wakes a waiter with no timeout
// - an event flag set that wakes a waiter with a timeout
// - an event flag set that wakes a waiter with no timeout
// - a message pipe cancel that wakes a receiver with a timeout
// - a message pipe cancel that wakes a receiver with no timeout
// For each it prints which d registers kept their marker, one bit each, and whether the others all
// hold one value, with its two words. waker_vfp_fill shows the semaphore signal with a timeout and
// the event set with and without one.
//
// On a PS Vita TV on firmware 3.65 every wake in this test happens in a thread context with the
// interrupts enabled, so the switch runs inside the call and the registers come back as after a
// blocking call. d2, d3 and d8 to d15 keep their marker and the others all hold 0x7FF8DEAD7F80DEAD,
// whether the waiter has a timeout or not, so the kept registers are 0x0000FF0C in every case.
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>

#include "test.h"
#include "threadmgr_extra.h"

#define T_PRIORITY 0x80
#define H_PRIORITY 0x60
#define CASES 5

static unsigned long long markers[32], after[CASES][32];
static SceUID sema, flag_timed, flag_plain, pipe_timed, pipe_plain, go;
static volatile int woke[CASES], h_quit;
static int results[CASES];
static int pipe_senders, pipe_receivers;

static int h_entry(SceSize args, void *argp) {
    (void)args;
    const int c = *(const int *)argp;
    while (!h_quit) {
        SceUInt timeout = 3 * TEST_WAIT_US;
        SceUInt32 bits;
        char buffer[4];
        SceSize moved;
        int result = 0;
        switch (c) {
        case 0: result = sceKernelWaitSema(sema, 1, NULL); break;
        case 1: result = sceKernelWaitEventFlag(flag_timed, 0x1, SCE_EVENT_WAITOR | SCE_EVENT_WAITCLEAR_PAT, &bits, &timeout); break;
        case 2: result = sceKernelWaitEventFlag(flag_plain, 0x1, SCE_EVENT_WAITOR | SCE_EVENT_WAITCLEAR_PAT, &bits, NULL); break;
        case 3: result = sceKernelReceiveMsgPipe(pipe_timed, buffer, sizeof(buffer), MSG_PIPE_MODE_FULL, &moved, &timeout); break;
        default: result = sceKernelReceiveMsgPipe(pipe_plain, buffer, sizeof(buffer), MSG_PIPE_MODE_FULL, &moved, NULL); break;
        }
        if (!h_quit && result != (int)0x80028005)
            woke[c]++;
    }
    return 0;
}

// Loads d0 to d31 from markers, calls fn(a0, a1, a2, a3) and stores d0 to d31 to out
static int call_with_all_d(int (*fn)(int, int, int, int), int a0, int a1, int a2, int a3, unsigned long long *out) {
    register int r0 __asm__("r0") = a0;
    register int r1 __asm__("r1") = a1;
    register int r2 __asm__("r2") = a2;
    register int r3 __asm__("r3") = a3;
    __asm__ volatile(
        "vldmia %[in0], {d0-d15}\n\t"
        "vldmia %[in16], {d16-d31}\n\t"
        "blx %[fn]\n\t"
        "vstmia %[out0], {d0-d15}\n\t"
        "vstmia %[out16], {d16-d31}\n\t"
        : "+r"(r0), "+r"(r1), "+r"(r2), "+r"(r3)
        : [in0] "r"(&markers[0]), [in16] "r"(&markers[16]), [out0] "r"(&out[0]), [out16] "r"(&out[16]), [fn] "r"(fn)
        : "r12", "lr", "memory", "cc", "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "d8", "d9",
          "d10", "d11", "d12", "d13", "d14", "d15", "d16", "d17", "d18", "d19", "d20", "d21", "d22", "d23",
          "d24", "d25", "d26", "d27", "d28", "d29", "d30", "d31");
    return r0;
}

#define SIGNAL ((int (*)(int, int, int, int))(void *)sceKernelSignalSema)
#define SET_FLAG ((int (*)(int, int, int, int))(void *)sceKernelSetEventFlag)
#define CANCEL_PIPE ((int (*)(int, int, int, int))(void *)sceKernelCancelMsgPipe)

static int t_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    sceKernelWaitSema(go, 1, NULL);
    results[0] = call_with_all_d(SIGNAL, sema, 1, 0, 0, after[0]);
    results[1] = call_with_all_d(SET_FLAG, flag_timed, 0x1, 0, 0, after[1]);
    results[2] = call_with_all_d(SET_FLAG, flag_plain, 0x1, 0, 0, after[2]);
    results[3] = call_with_all_d(CANCEL_PIPE, pipe_timed, (int)&pipe_senders, (int)&pipe_receivers, 0, after[3]);
    results[4] = call_with_all_d(CANCEL_PIPE, pipe_plain, (int)&pipe_senders, (int)&pipe_receivers, 0, after[4]);
    return 0;
}

static void print_case(const char *name, int result, const unsigned long long *regs) {
    unsigned long long other = 0;
    unsigned int kept = 0, same = 1;
    int others = 0;
    for (int d = 0; d < 32; d++) {
        if (regs[d] == markers[d]) {
            kept |= 1U << d;
        } else if (!others) {
            other = regs[d];
            others = 1;
        } else if (regs[d] != other) {
            same = 0;
        }
    }
    PRINTF(result, "%s: the result", name);
    PRINTF(kept, "%s: the d registers that kept their marker, one bit each", name);
    PRINTF(same, "%s: the other registers all hold one value", name);
    PRINTF((unsigned int)(other >> 32), "%s: that value's high word", name);
    PRINTF((unsigned int)other, "%s: that value's low word", name);
}

int main(void) {
    for (int d = 0; d < 32; d++)
        markers[d] = (unsigned long long)(0xC1000000U + (unsigned int)d) << 32 | (0xC2000000U + (unsigned int)d);
    const int orig_mask = sceKernelGetThreadCpuAffinityMask(0);
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_2);
    TEST_WAIT_FOR(sceKernelGetCpuId() == 2);

    sema = sceKernelCreateSema("sema", 0, 0, 1, NULL);
    go = sceKernelCreateSema("go", 0, 0, 1, NULL);
    flag_timed = sceKernelCreateEventFlag("timed", 0, 0, NULL);
    flag_plain = sceKernelCreateEventFlag("plain", 0, 0, NULL);
    pipe_timed = sceKernelCreateMsgPipe("timed", MSG_PIPE_TYPE_USER, 0, 16, NULL);
    pipe_plain = sceKernelCreateMsgPipe("plain", MSG_PIPE_TYPE_USER, 0, 16, NULL);
    static const SceUInt32 wait_types[CASES] = { WAIT_TYPE_SEMA, WAIT_TYPE_EVENT_FLAG, WAIT_TYPE_EVENT_FLAG, WAIT_TYPE_MSG_PIPE, WAIT_TYPE_MSG_PIPE };
    const SceUID ids[CASES] = { sema, flag_timed, flag_plain, pipe_timed, pipe_plain };
    SceUID h[CASES];
    for (int c = 0; c < CASES; c++) {
        h[c] = sceKernelCreateThread("h", h_entry, H_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
        sceKernelStartThread(h[c], sizeof(c), &c);
        TEST_WAIT_FOR(test_in_wait(h[c], wait_types[c], ids[c]));
    }
    const SceUID t = sceKernelCreateThread("t", t_entry, T_PRIORITY, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, NULL);
    sceKernelStartThread(t, 0, NULL);
    TEST_WAIT_FOR(test_in_wait(t, WAIT_TYPE_SEMA, go));
    sceKernelSignalSema(go, 1);
    SceUInt timeout = 3 * TEST_WAIT_US;
    sceKernelWaitThreadEnd(t, NULL, &timeout);

    TEST_WAIT_FOR(woke[0] == 1 && woke[1] == 1 && woke[2] == 1 && woke[3] == 1 && woke[4] == 1);
    for (int c = 0; c < CASES; c++)
        PRINTF(woke[c] == 1, "H%d woke once", c + 1);
    print_case("a semaphore signal that wakes a waiter with no timeout", results[0], after[0]);
    print_case("an event flag set that wakes a waiter with a timeout", results[1], after[1]);
    print_case("an event flag set that wakes a waiter with no timeout", results[2], after[2]);
    print_case("a message pipe cancel that wakes a receiver with a timeout", results[3], after[3]);
    print_case("a message pipe cancel that wakes a receiver with no timeout", results[4], after[4]);

    h_quit = 1;
    sceKernelSignalSema(sema, 1);
    sceKernelSetEventFlag(flag_timed, 0x1);
    sceKernelSetEventFlag(flag_plain, 0x1);
    sceKernelCancelMsgPipe(pipe_timed, NULL, NULL);
    sceKernelCancelMsgPipe(pipe_plain, NULL, NULL);
    timeout = TEST_WAIT_US;
    for (int c = 0; c < CASES; c++) {
        sceKernelWaitThreadEnd(h[c], NULL, &timeout);
        sceKernelDeleteThread(h[c]);
    }
    sceKernelDeleteThread(t);
    sceKernelDeleteSema(sema);
    sceKernelDeleteSema(go);
    sceKernelDeleteEventFlag(flag_timed);
    sceKernelDeleteEventFlag(flag_plain);
    sceKernelDeleteMsgPipe(pipe_timed);
    sceKernelDeleteMsgPipe(pipe_plain);
    sceKernelChangeThreadCpuAffinityMask(0, orig_mask);
    test_exit();
    return 0;
}
