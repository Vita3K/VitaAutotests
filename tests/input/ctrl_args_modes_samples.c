// The argument checks, the sampling mode and the samples of the pad calls, with nothing held on the
// pad. The cases:
// - the count 0, the count 65, port 5 and port -1 through every read and peek call (the Positive,
//   Negative, 2, Ext and Ext2 forms)
// - the peek of ports 1 to 4
// - the sampling mode set to 1, 2, 3, 4 and -1, read back, and the Ext mode set to 5
// - a peek of the Positive and the Negative forms in the digital mode, their buttons, sticks and
//   reserved bytes, and the order and the age of the time stamps
// - last, a NULL buffer through every read and peek call, the port info and the mode get
//
// On a PS Vita TV on firmware 3.65 every call with a count outside 1 to 64, a NULL buffer or a
// port above 4 gives 0x80340001, and so does the port info with no buffer. A peek of ports 1 to 4
// gives the count asked for. The mode calls return the old mode, so setting 1 and then 2 gives 0
// and then 1. Mode 3 is taken and gives the old mode 2, and the mode reads back as 3 after it,
// while 4 and -1 give 0x80340001 and the mode is kept. Setting mode 0 after that gives 3. The Ext
// mode 5 gives 0x80340001. sceCtrlGetSamplingMode writes exactly the 4 byte mode word and no byte
// around it, and gives 0x80340001 for a NULL buffer. In the digital mode the four sticks read
// 0x80, the Negative button word is the Positive one inverted in all 32 bits, and the 16 bytes
// after the sticks are 0. A read of one sample returns 1 and the time stamp of a peek after it is
// not newer than the process time and is less than a second older. Two peeks of 2 samples give
// older time stamps first, and two peeks back to back give the same time stamp of the newest
// sample, in at least one of three tries.
#include <psp2/ctrl.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>

#include "test.h"

typedef int (*pad_call)(int port, SceCtrlData *data, int count);

struct pad_entry {
    const char *name;
    pad_call call;
};

static const struct pad_entry pad_calls[] = {
    { "peek positive", sceCtrlPeekBufferPositive },
    { "peek positive 2", sceCtrlPeekBufferPositive2 },
    { "peek positive ext", sceCtrlPeekBufferPositiveExt },
    { "peek positive ext 2", sceCtrlPeekBufferPositiveExt2 },
    { "peek negative", sceCtrlPeekBufferNegative },
    { "peek negative 2", sceCtrlPeekBufferNegative2 },
    { "read positive", sceCtrlReadBufferPositive },
    { "read positive 2", sceCtrlReadBufferPositive2 },
    { "read positive ext", sceCtrlReadBufferPositiveExt },
    { "read positive ext 2", sceCtrlReadBufferPositiveExt2 },
    { "read negative", sceCtrlReadBufferNegative },
    { "read negative 2", sceCtrlReadBufferNegative2 },
};

static SceCtrlData pads[65];

static void argument_cases(const struct pad_entry *entry) {
    PRINTF(entry->call(0, pads, 0), "%s with count 0", entry->name);
    PRINTF(entry->call(0, pads, 65), "%s with count 65", entry->name);
    PRINTF(entry->call(5, pads, 1), "%s on port 5", entry->name);
    PRINTF(entry->call(-1, pads, 1), "%s on port -1", entry->name);
}

// sceCtrlGetSamplingMode writes a 4 byte word, while the mode enum is one byte with this compiler,
// so the call gets a buffer with room around the word, at offset 16, and the bytes it changed are
// counted.
static unsigned char mode_buffer[64];

static int get_mode(SceCtrlPadInputMode *mode) {
    sceClibMemset(mode_buffer, 0xAB, sizeof(mode_buffer));
    const int result = sceCtrlGetSamplingMode((SceCtrlPadInputMode *)(mode_buffer + 16));
    sceClibMemcpy(mode, mode_buffer + 16, sizeof(*mode));
    return result;
}

// The offsets from the mode word of the first and last byte the last get changed, and how many
static void print_mode_writes(void) {
    int first = 64, last = -1, count = 0;
    for (int i = 0; i < 64; i++) {
        if (mode_buffer[i] != 0xAB) {
            if (first == 64)
                first = i;
            last = i;
            count++;
        }
    }
    PRINT("get mode, bytes changed", count);
    PRINT("get mode, first changed byte from the mode word", first - 16);
    PRINT("get mode, last changed byte from the mode word", last - 16);
}

// The mode set call with a full width mode, since the enum parameter type is one byte with this
// compiler and would cut -1 to 0xFF
int ctrl_set_mode(int mode) __asm__("sceCtrlSetSamplingMode");

// The NULL buffer cases, run last so a crash on them loses nothing else
static void null_cases(void) {
    for (unsigned i = 0; i < sizeof(pad_calls) / sizeof(pad_calls[0]); i++)
        PRINTF(pad_calls[i].call(0, NULL, 1), "%s with no buffer", pad_calls[i].name);
    PRINT("port info with no buffer", sceCtrlGetControllerPortInfo(NULL));
    PRINT("get mode with no buffer", sceCtrlGetSamplingMode(NULL));
}

static void mode_cases(void) {
    SceCtrlPadInputMode mode = (SceCtrlPadInputMode)-1;
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_DIGITAL);
    PRINT("get mode", get_mode(&mode));
    PRINT("mode after setting digital", mode);
    print_mode_writes();
    PRINT("set mode 1", sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG));
    PRINT("set mode 2", sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE));
    PRINT("get mode", get_mode(&mode));
    PRINT("mode after setting 2", mode);
    PRINT("set mode 3", ctrl_set_mode(3));
    PRINT("set mode 4", ctrl_set_mode(4));
    PRINT("set mode -1", ctrl_set_mode(-1));
    PRINT("get mode", get_mode(&mode));
    PRINT("mode after the refused modes", mode);
    PRINT("set ext mode 5", sceCtrlSetSamplingModeExt(5));
    PRINT("set mode 0", sceCtrlSetSamplingMode(SCE_CTRL_MODE_DIGITAL));
    PRINT("get mode", get_mode(&mode));
    PRINT("mode after setting 0", mode);
}

int main(void) {
    for (unsigned i = 0; i < sizeof(pad_calls) / sizeof(pad_calls[0]); i++)
        argument_cases(&pad_calls[i]);

    for (int port = 1; port <= 4; port++)
        PRINTF(sceCtrlPeekBufferPositive(port, pads, 1), "peek positive on port %d", port);

    mode_cases();

    // The first read waits for a sample, so the ring holds a real one after it
    const int read_result = sceCtrlReadBufferPositive(0, pads, 1);
    static SceCtrlData positive[2];
    static SceCtrlData negative[2];
    const int peek_positive = sceCtrlPeekBufferPositive(0, positive, 2);
    const int peek_negative = sceCtrlPeekBufferNegative(0, negative, 2);
    const unsigned long long now = sceKernelGetProcessTimeWide();
    int same_stamp = 0;
    static SceCtrlData first;
    static SceCtrlData second;
    for (int tries = 0; tries < 3 && !same_stamp; tries++) {
        sceCtrlPeekBufferPositive(0, &first, 1);
        sceCtrlPeekBufferPositive(0, &second, 1);
        same_stamp = first.timeStamp == second.timeStamp;
    }
    const SceCtrlData *newest = &positive[1];
    const unsigned long long stamp = newest->timeStamp;
    const int buttons_inverted = negative[1].buttons == ~positive[1].buttons;
    int sticks_neutral = 1;
    int reserved_zero = 1;
    for (int i = 0; i < 2; i++) {
        sticks_neutral &= positive[i].lx == 0x80 && positive[i].ly == 0x80 && positive[i].rx == 0x80 && positive[i].ry == 0x80;
        const unsigned char *bytes = (const unsigned char *)&positive[i];
        for (int j = 16; j < 32; j++)
            reserved_zero &= bytes[j] == 0;
    }

    PRINT("read of 1 sample", read_result);
    PRINT("peek positive of 2", peek_positive);
    PRINT("peek negative of 2", peek_negative);
    PRINT("negative buttons are the positive ones inverted", buttons_inverted);
    PRINT("sticks are 0x80 in the digital mode", sticks_neutral);
    PRINT("the 16 bytes after the sticks are 0", reserved_zero);
    PRINT("older time stamp is not newer", positive[0].timeStamp <= positive[1].timeStamp);
    PRINT("newest time stamp is not past the process time", stamp <= now);
    PRINT("newest time stamp is less than a second old", now - stamp < 1000000);
    PRINT("two peeks give the same time stamp", same_stamp);

    null_cases();

    test_exit();
    return 0;
}
