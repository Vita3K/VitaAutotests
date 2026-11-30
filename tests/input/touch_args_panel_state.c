// The argument checks, the panel info, the sampling state and the idle samples of the touch calls,
// with no finger on either panel. The cases:
// - the read and the peek on port 2, on port -1, with count 0 and with count 65
// - the panel info of both ports and of port 2
// - the sampling state set to 2 and on port 2, read back on port 2, then stopped and started twice
//   on port 0
// - a peek of 8 samples with sampling stopped and started, and a read after the start
// - the touch force enabled and disabled on both ports
// - last, no buffer for the read, the peek, the panel info and the state get
//
// On a PS Vita TV on firmware 3.65 every read and peek with a count outside 1 to 64, no buffer or a
// port above 1 gives 0x80350001, so do the panel info on port 2 or with no buffer and the sampling
// state calls with a state above 1, a port above 1 or no buffer. The front panel info is 0 0 1919
// 1087 for the active area, the same for the display area, and the force range 1 to 128. The back
// one has the active area 0 108 1919 889, the display area 0 0 1919 1087 and the same force range,
// and the 30 reserved bytes of both are 0. The set state call returns the old state, so a stop
// returns the state read before, the first start returns 0, the second one returns 1 and the stop
// after them returns 1. A peek of 8 samples gives 8 with every report count
// 0, stopped or started. A read after the start gives 1, its time stamp is not newer than the process
// time and less than a second older. Enabling and disabling the force gives 0.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/touch.h>

#include "test.h"

static SceTouchData data[65];

static void argument_cases(const char *name, int (*call)(SceUInt32, SceTouchData *, SceUInt32)) {
    PRINTF(call(2, data, 1), "%s on port 2", name);
    PRINTF(call(0xFFFFFFFF, data, 1), "%s on port -1", name);
    PRINTF(call(0, data, 0), "%s with count 0", name);
    PRINTF(call(0, data, 65), "%s with count 65", name);
}

static void panel_case(int port) {
    SceTouchPanelInfo info;
    sceClibMemset(&info, 0xFF, sizeof(info));
    PRINTF(sceTouchGetPanelInfo(port, &info), "panel info of port %d", port);
    PRINTF(info.minAaX, "port %d min active x", port);
    PRINTF(info.minAaY, "port %d min active y", port);
    PRINTF(info.maxAaX, "port %d max active x", port);
    PRINTF(info.maxAaY, "port %d max active y", port);
    PRINTF(info.minDispX, "port %d min display x", port);
    PRINTF(info.minDispY, "port %d min display y", port);
    PRINTF(info.maxDispX, "port %d max display x", port);
    PRINTF(info.maxDispY, "port %d max display y", port);
    PRINTF(info.minForce, "port %d min force", port);
    PRINTF(info.maxForce, "port %d max force", port);
    int reserved_zero = 1;
    for (int i = 0; i < 30; i++)
        reserved_zero &= info.reserved[i] == 0;
    PRINTF(reserved_zero, "port %d reserved bytes are 0", port);
}

// The NULL buffer cases, run last so a crash on them loses nothing else
static void null_cases(void) {
    PRINT("read with no buffer", sceTouchRead(0, NULL, 1));
    PRINT("peek with no buffer", sceTouchPeek(0, NULL, 1));
    PRINT("panel info with no buffer", sceTouchGetPanelInfo(0, NULL));
    PRINT("get state with no buffer", sceTouchGetSamplingState(0, NULL));
}

// Counts the reports of every sample of the last call
static int report_total(int samples) {
    int total = 0;
    for (int i = 0; i < samples; i++)
        total += data[i].reportNum;
    return total;
}

int main(void) {
    argument_cases("read", sceTouchRead);
    argument_cases("peek", sceTouchPeek);

    panel_case(0);
    panel_case(1);
    PRINT("panel info of port 2", sceTouchGetPanelInfo(2, &(SceTouchPanelInfo){ 0 }));

    // The state enum is one byte with this compiler while the get call writes a 4 byte word, so the
    // state is read into a word
    SceUInt32 state = 7;
    PRINT("get state of port 0", sceTouchGetSamplingState(0, (SceTouchSamplingState *)&state));
    const SceUInt32 initial = state;
    PRINT("get state of port 2", sceTouchGetSamplingState(2, (SceTouchSamplingState *)&state));
    PRINT("set state 2", sceTouchSetSamplingState(0, 2));
    PRINT("set state on port 2", sceTouchSetSamplingState(2, SCE_TOUCH_SAMPLING_STATE_START));

    PRINT("stop on port 0 returns the old state", sceTouchSetSamplingState(0, SCE_TOUCH_SAMPLING_STATE_STOP) == (int)initial);
    const int peek_stopped = sceTouchPeek(0, data, 8);
    const int stopped_reports = report_total(8);

    PRINT("start on port 0", sceTouchSetSamplingState(0, SCE_TOUCH_SAMPLING_STATE_START));
    PRINT("start on port 0 again", sceTouchSetSamplingState(0, SCE_TOUCH_SAMPLING_STATE_START));
    PRINT("get state of port 0", sceTouchGetSamplingState(0, (SceTouchSamplingState *)&state));
    PRINT("state of port 0", state);
    const int read_result = sceTouchRead(0, data, 1);
    const unsigned long long now = sceKernelGetProcessTimeWide();
    const unsigned long long stamp = data[0].timeStamp;
    const int read_reports = report_total(1);
    const int peek_started = sceTouchPeek(0, data, 8);
    const int started_reports = report_total(8);
    PRINT("peek of 8 samples with sampling stopped", peek_stopped);
    PRINT("reports in them", stopped_reports);
    PRINT("read of 1 sample", read_result);
    PRINT("reports in it", read_reports);
    PRINT("time stamp is not past the process time", stamp <= now);
    PRINT("time stamp is less than a second old", now - stamp < 1000000);
    PRINT("peek of 8 samples with sampling started", peek_started);
    PRINT("reports in them", started_reports);
    PRINT("stop on port 0", sceTouchSetSamplingState(0, SCE_TOUCH_SAMPLING_STATE_STOP));
    PRINT("get state of port 0", sceTouchGetSamplingState(0, (SceTouchSamplingState *)&state));
    PRINT("state of port 0", state);

    PRINT("enable force on port 0", sceTouchEnableTouchForce(0));
    PRINT("disable force on port 0", sceTouchDisableTouchForce(0));
    PRINT("enable force on port 1", sceTouchEnableTouchForce(1));
    PRINT("disable force on port 1", sceTouchDisableTouchForce(1));

    sceTouchSetSamplingState(0, initial);
    null_cases();
    test_exit();
    return 0;
}
