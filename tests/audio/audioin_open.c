// Opening audio input ports: which types, grains and frequencies a port takes, in which order the
// arguments are checked, and how many ports a process can have. Nothing is recorded, and no sample
// is read. The cases:
// - the id of a port, releasing it, releasing it again, and releasing an id that was never given
// - a table of types, grains and frequencies, each opened and released at once
// - the order of the checks, with a bad type and a param, a bad frequency and a bad grain together
// - a second open in the same process, of the same type and of another one
// - sceAudioInInput with a NULL buffer, a wrong id and a released id
//
// On a PS Vita TV on firmware 3.65 a port id is a value from 0x80 to 0xFF, never 0, and releasing
// it gives 0. Releasing it again or an id that was never given gives 0x80260109. Types 1, 3 and
// 14 give 0x80260104, and type 0x400 opens a port and gives 0. A raw port (type 2 or 0x12) takes
// 48000 with 768 and 16000 with 256, another grain with 48000 or 16000 gives 0x80260102 and
// another frequency gives 0x80260103. A voice port (type 0 or 0x10) takes 16000 with a grain of
// 256 or 512, another frequency gives 0x80260103 and another grain gives 0x80260102. Type 0x1f
// takes only 48000 with 768, and a bad frequency is tested before a bad grain. A param other than
// 0 gives 0x80260106, after the type, the grain and the frequency are checked. A process with a
// port open gets 0x80260107 from another open of any type. sceAudioInInput gives 0x80260105 for a
// NULL buffer on an open port, and 0x80260109 for a port id that isn't open.
#include <psp2/audioin.h>

#include "audioin_extra.h"
#include "test.h"

// The open call with full width arguments, since its enum parameter types are one byte with this
// compiler and would cut a type of 0x400 to 0
int audioin_open_port(int type, int grain, int freq, int param) __asm__("sceAudioInOpenPort");

// Returns 0 if a port opens with a good id and releases it, 1 if the id is out of range, or the
// error. The release has to give 0.
static int open_result(int type, int grain, int freq, int param) {
    const int port = audioin_open_port(type, grain, freq, param);
    if (port < 0)
        return port;
    const int in_range = port >= 0x80 && port <= 0xFF;
    const int released = sceAudioInReleasePort(port);
    return released != 0 ? released : (in_range ? 0 : 1);
}

typedef struct OpenCase {
    int type;
    int grain;
    int freq;
    int param;
} OpenCase;

int main(void) {
    char buf[1024] = { 0 };

    // The id and the release
    const int port = sceAudioInOpenPort(SCE_AUDIO_IN_PORT_TYPE_VOICE, 256, 16000, SCE_AUDIO_IN_PARAM_FORMAT_S16_MONO);
    PRINT("open a voice port", port >= 0);
    if (port >= 0) {
        PRINT("the id is from 0x80 to 0xFF", port >= 0x80 && port <= 0xFF);
        PRINT("input into a NULL buffer", sceAudioInInput(port, NULL));
        PRINT("input on a wrong id", sceAudioInInput(0x1234, buf));
        PRINT("release it", sceAudioInReleasePort(port));
        PRINT("release it again", sceAudioInReleasePort(port));
        PRINT("input on the released id", sceAudioInInput(port, buf));
        PRINT("release the id 0", sceAudioInReleasePort(0));
    }

    // Types, grains and frequencies
    static const OpenCase cases[] = {
        { 1, 256, 16000, 0 },
        { 3, 256, 16000, 0 },
        { 14, 256, 16000, 0 },
        { 0x400, 256, 16000, 0 },
        { 2, 768, 48000, 0 },
        { 2, 256, 16000, 0 },
        { 0x12, 768, 48000, 0 },
        { 2, 256, 48000, 0 },
        { 2, 768, 16000, 0 },
        { 2, 256, 8000, 0 },
        { 0, 256, 48000, 0 },
        { 0, 128, 16000, 0 },
        { 0, 512, 16000, 0 },
        { 0x10, 256, 16000, 0 },
        { 0x1f, 768, 48000, 0 },
        { 0x1f, 768, 16000, 0 },
        { 0x1f, 256, 48000, 0 },
        { 0, 256, 16000, 1 },
    };
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        PRINTF(open_result(cases[i].type, cases[i].grain, cases[i].freq, cases[i].param),
               "open type 0x%X with grain %d and %d Hz and param %d", cases[i].type, cases[i].grain, cases[i].freq, cases[i].param);

    // The order of the checks
    PRINT("a bad type with a param", open_result(1, 256, 16000, 1));
    PRINT("a bad frequency and grain with a param", open_result(0, 100, 8000, 1));
    PRINT("a bad grain with a param", open_result(0, 100, 16000, 1));

    // A second port in the same process
    const int first = sceAudioInOpenPort(SCE_AUDIO_IN_PORT_TYPE_VOICE, 256, 16000, SCE_AUDIO_IN_PARAM_FORMAT_S16_MONO);
    PRINT("open the first port", first >= 0);
    PRINT("open another voice port", open_result(0, 256, 16000, 0));
    PRINT("open a raw port", open_result(2, 768, 48000, 0));
    PRINT("open a bad port", open_result(1, 256, 16000, 0));
    if (first >= 0)
        PRINT("release the first port", sceAudioInReleasePort(first));
    const int raw = sceAudioInOpenPort(SCE_AUDIO_IN_PORT_TYPE_RAW, 768, 48000, SCE_AUDIO_IN_PARAM_FORMAT_S16_MONO);
    PRINT("open the raw port", raw >= 0);
    PRINT("open a voice port next to it", open_result(0, 256, 16000, 0));
    if (raw >= 0)
        PRINT("release the raw port", sceAudioInReleasePort(raw));
    PRINT("open a voice port after that", open_result(0, 256, 16000, 0));

    test_exit();
    return 0;
}
