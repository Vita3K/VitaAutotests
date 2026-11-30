// Releasing audio output ports that were never opened, and changing the config of a main, a bgm and
// a voice port. The cases:
// - sceAudioOutReleasePort of ids with class byte 1 and 2 that were never opened, of ids with a class
//   byte above 2, and of the id 9 of class 0
// - sceAudioOutSetConfig with a mode of -1 and a new length, then with the mode given and the length
//   or the frequency changed, then with only the mode changed, on one port of each type
//
// On a PS Vita TV on firmware 3.65 releasing a never opened port with class byte 1 or 2 gives
// 0x80260001, like a port that is closed. A class byte above 2 gives 0x8026000A, and the id 9 of
// class 0 gives 0x80260003. A mode of -1 keeps the mode on every type, so a new length of 512 with it
// gives 0 and is taken. A length of -1 or a frequency of -1 keeps the value too. A new length of 512 gives 0 on every type. A frequency of 44100 gives 0 on the bgm and the
// voice port and 0x80260008 on the main port, which takes only 48000, and keeps 48000. Setting only
// the mode to mono gives 0.
#include <psp2/audioout.h>

#include "test.h"

// The set call with a full width mode, since the mode enum is one byte with this compiler and would
// cut -1 to 0xFF
int audioout_set_config(int port, int len, int freq, int mode) __asm__("sceAudioOutSetConfig");

int main(void) {
    PRINT("release the never opened id 0x100", sceAudioOutReleasePort(0x100));
    PRINT("release the never opened id 0x200", sceAudioOutReleasePort(0x200));
    PRINT("release the id 0x300", sceAudioOutReleasePort(0x300));
    PRINT("release the id 0x7F00", sceAudioOutReleasePort(0x7F00));
    PRINT("release the id 9", sceAudioOutReleasePort(9));

    static const char *const types[] = { "main", "bgm", "voice" };
    for (int type = 0; type < 3; type++) {
        const int port = sceAudioOutOpenPort(type, 256, 48000, SCE_AUDIO_OUT_MODE_STEREO);
        PRINTF(port >= 0, "%s: open a port", types[type]);
        if (port < 0)
            continue;
        const int bad_mode = audioout_set_config(port, 512, -1, -1);
        const int bad_mode_len = sceAudioOutGetConfig(port, SCE_AUDIO_OUT_CONFIG_TYPE_LEN);
        const int len_result = audioout_set_config(port, 512, -1, SCE_AUDIO_OUT_MODE_STEREO);
        const int len = sceAudioOutGetConfig(port, SCE_AUDIO_OUT_CONFIG_TYPE_LEN);
        const int freq_result = audioout_set_config(port, -1, 44100, SCE_AUDIO_OUT_MODE_STEREO);
        const int freq = sceAudioOutGetConfig(port, SCE_AUDIO_OUT_CONFIG_TYPE_FREQ);
        const int mode_result = audioout_set_config(port, -1, -1, SCE_AUDIO_OUT_MODE_MONO);
        const int mode = sceAudioOutGetConfig(port, SCE_AUDIO_OUT_CONFIG_TYPE_MODE);
        PRINTF(bad_mode, "%s: set the length to 512 with mode -1", types[type]);
        PRINTF(bad_mode_len, "%s: its length after it", types[type]);
        PRINTF(len_result, "%s: set the length to 512 and keep the frequency", types[type]);
        PRINTF(len, "%s: its length after that", types[type]);
        PRINTF(freq_result, "%s: set the frequency to 44100 and keep the length", types[type]);
        PRINTF(freq, "%s: its frequency after that", types[type]);
        PRINTF(mode_result, "%s: set mono and keep the rest", types[type]);
        PRINTF(mode, "%s: its mode after that", types[type]);
        PRINTF(sceAudioOutReleasePort(port), "%s: release it", types[type]);
    }

    test_exit();
    return 0;
}
