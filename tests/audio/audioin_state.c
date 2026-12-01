// The state calls of audio input: the mic gain, the status call, the adopt call and the input
// selection. The mute is a device setting that this test leaves alone. Nothing is recorded, and no
// sample is read. The cases:
// - sceAudioInGetAdopt for the types 0 to 3 without a port and with a port open
// - sceAudioInGetMicGain and sceAudioInSetMicGain on an open port, with big values, and on ports that
//   aren't open
// - sceAudioInGetStatus of an input select it doesn't know
// - sceAudioInSelectInput with the input that is selected now
//
// On a PS Vita TV on firmware 3.65 sceAudioInGetAdopt gives 0x80260104 for the types 1 and 3, and for
// the types 0 and 2 gives 1 for the app in the foreground that has a port open and 0 without one.
// The mic gain of a new port is 0x1060 and it stores the low 16 bits of what is set, so 0x1234 gives
// 0x1234 and 0x12345678 gives 0x5678, while 0x8001 reads back as 0xBFFF8001. Both calls give
// 0x80260104 for a port that isn't open.
// sceAudioInGetStatus of 5 gives 0x8026010B or 0x80260106 by the version the app was built for.
// Selecting the input that is selected now gives 0.
#include <psp2/audioin.h>

#include "audioin_extra.h"
#include "test.h"

int main(void) {
    // Adopt without a port
    PRINT("adopt of type 0 without a port", sceAudioInGetAdopt(0));
    PRINT("adopt of type 2 without a port", sceAudioInGetAdopt(2));
    PRINT("adopt of type 1", sceAudioInGetAdopt(1));
    PRINT("adopt of type 3", sceAudioInGetAdopt(3));

    // The mic gain, on a port that is open
    const int port = sceAudioInOpenPort(SCE_AUDIO_IN_PORT_TYPE_VOICE, 256, 16000, SCE_AUDIO_IN_PARAM_FORMAT_S16_MONO);
    PRINT("open a voice port", port >= 0);
    if (port >= 0) {
        const int adopt0 = sceAudioInGetAdopt(0);
        const int adopt2 = sceAudioInGetAdopt(2);
        const int initial = sceAudioInGetMicGain(port);
        const int set_small = sceAudioInSetMicGain(port, 0x1234);
        const int small = sceAudioInGetMicGain(port);
        const int set_big = sceAudioInSetMicGain(port, 0x12345678);
        const int big = sceAudioInGetMicGain(port);
        const int set_negative = sceAudioInSetMicGain(port, 0x8001);
        const int negative = sceAudioInGetMicGain(port);
        PRINT("adopt of type 0 with a port", adopt0);
        PRINT("adopt of type 2 with a port", adopt2);
        PRINT("the initial mic gain", initial);
        PRINT("set the mic gain to 0x1234", set_small);
        PRINT("the mic gain after it", small);
        PRINT("set the mic gain to 0x12345678", set_big);
        PRINT("the mic gain after it", big);
        PRINT("set the mic gain to 0x8001", set_negative);
        PRINT("the mic gain after it", negative);
        PRINT("release the port", sceAudioInReleasePort(port));
        PRINT("get the mic gain of the released port", sceAudioInGetMicGain(port));
        PRINT("set the mic gain of the released port", sceAudioInSetMicGain(port, 1));
    }
    PRINT("get the mic gain of port 0x1234", sceAudioInGetMicGain(0x1234));
    PRINT("set the mic gain of port 0x1234", sceAudioInSetMicGain(0x1234, 1));

    const int select5 = sceAudioInGetStatus(5);
    PRINT("the status of select 5 is one of the two errors", select5 == (int)0x8026010B || select5 == (int)0x80260106);

    // The input selection
    const int input = sceAudioInGetInput();
    PRINT("select the input that is selected", audioin_select_input(input));

    test_exit();
    return 0;
}
