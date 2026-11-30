// The sampling start and stop of the motion library and the checks of the state call. The cases:
// - the state, the state with no buffer and the stop before the sampling is started
// - the start, a second start, and the state with no buffer while sampling
// - 200 state calls in a row, which must not wait for a sample
// - the stop, a second stop and the state after the stop
//
// On a PS Vita TV on firmware 3.65 the state and the stop before the start give 0x80360206, and so
// does the state with no buffer, since the sampling check comes before the buffer check. The start
// gives 0 and a second start gives 0x80360207. The state with no buffer while sampling gives
// 0x80360209. Every one of 200 state calls in a row gives 0 and the calls together take less than a
// second, as the state is computed from the samples already there and never waits. The stop gives 0,
// a second stop gives 0x80360206 and so does the state after it.
#include <psp2/kernel/processmgr.h>
#include <psp2/motion.h>

#include "test.h"

int main(void) {
    static SceMotionState state;
    PRINT("state before the start", sceMotionGetState(&state));
    PRINT("state with no buffer before the start", sceMotionGetState(NULL));
    PRINT("stop before the start", sceMotionStopSampling());

    PRINT("start", sceMotionStartSampling());
    PRINT("second start", sceMotionStartSampling());
    PRINT("state with no buffer", sceMotionGetState(NULL));

    int all_ok = 1;
    const unsigned long long begin = sceKernelGetProcessTimeWide();
    for (int i = 0; i < 200; i++)
        all_ok &= sceMotionGetState(&state) == 0;
    const unsigned long long elapsed = sceKernelGetProcessTimeWide() - begin;
    PRINT("200 state calls all gave 0", all_ok);
    PRINT("they took less than a second", elapsed < 1000000);

    PRINT("stop", sceMotionStopSampling());
    PRINT("second stop", sceMotionStopSampling());
    PRINT("state after the stop", sceMotionGetState(&state));

    test_exit();
    return 0;
}
