// Which byte sequences a path name may hold, read by sceIoGetstat of a missing name in the fixture,
// so a name the path checks take gives 0x80010002 and one they refuse gives 0x80010016. The cases
// are names made of "a", the bytes of the case, and "b":
// - a two byte character (U+00E9), a three byte one (U+3042) and a four byte one (U+1F600)
// - the overlong two byte forms C0 80 and C1 81
// - an encoded surrogate ED A0 80, and F4 90 80 80, which is above U+10FFFF
// - the five and six byte forms F8 88 80 80 80 and FC 84 80 80 80 80
// - the lead bytes FE and FF
// - a lead byte E3 followed by a byte that isn't a continuation, and E3 81 cut short at the end of
//   the name
//
// On a PS Vita TV on firmware 3.65 the two, three and four byte characters, the surrogate, the
// form above U+10FFFF and the five and six byte forms are all taken and give 0x80010002. The
// overlong C0 and C1 forms, the lead bytes FE and FF, a lead byte without its continuation bytes
// and a sequence cut short give 0x80010016.
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include "test.h"

#define DIR_PATH "ux0:data/vita-autotests/io_path_utf8_forms"

struct form {
    const char *label;
    const char *bytes;
};

static const struct form forms[] = {
    { "two byte character", "\xC3\xA9" },
    { "three byte character", "\xE3\x81\x82" },
    { "four byte character", "\xF0\x9F\x98\x80" },
    { "overlong C0 80", "\xC0\x80" },
    { "overlong C1 81", "\xC1\x81" },
    { "surrogate ED A0 80", "\xED\xA0\x80" },
    { "above U+10FFFF, F4 90 80 80", "\xF4\x90\x80\x80" },
    { "five byte form F8 88 80 80 80", "\xF8\x88\x80\x80\x80" },
    { "six byte form FC 84 80 80 80 80", "\xFC\x84\x80\x80\x80\x80" },
    { "lead byte FE", "\xFE" },
    { "lead byte FF", "\xFF" },
    { "E3 then a byte that isn't a continuation", "\xE3\x41\x42" },
    { "E3 81 at the end", "\xE3\x81" },
};

int main(void) {
    sceIoMkdir("ux0:data/vita-autotests", 0777);
    sceIoMkdir(DIR_PATH, 0777);
    static char path[256];
    for (unsigned int i = 0; i < sizeof(forms) / sizeof(forms[0]); i++) {
        sceClibSnprintf(path, sizeof(path), DIR_PATH "/a%sb", forms[i].bytes);
        SceIoStat stat;
        PRINTF(sceIoGetstat(path, &stat), "%s", forms[i].label);
    }
    // The last case ends the name with the cut sequence
    sceClibSnprintf(path, sizeof(path), DIR_PATH "/a\xE3\x81");
    SceIoStat stat;
    PRINT("E3 81 at the end of the path", sceIoGetstat(path, &stat));
    sceIoRmdir(DIR_PATH);
    test_exit();
    return 0;
}
