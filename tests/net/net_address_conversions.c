// sceNetInetPton, sceNetInetNtop, sceNetEtherStrton and sceNetEtherNtostr, before and after
// sceNetInit. Output buffers are filled with a marker first, and errno is set to 77 before each call.
//
// On a PS Vita TV on firmware 3.65 the Ether calls fail with 0x804101C8 before init. Pton supports
// only IPv4, family 2, and fails with 0x8041012F for any other family. It reads four decimal parts of
// 0 to 255 with no leading zeros, which end at the end of the string or at any whitespace, and returns
// 1 for an address and 0 for anything else, without writing errno. Ntop writes only IPv4 too: another
// family gives NULL and errno 0x2F, and a size too small for the text and its terminator gives NULL
// and errno 0x1C. Strton reads two hex digits at the start of every 3 characters, whatever separates
// them, with a letter past f counted as 16 and up, and returns 0. It reads past the end of a shorter
// string, so none is here. Ntostr writes lowercase hex with colons and fails with 0x80410116 for a
// size under 18.
#include <psp2/kernel/clib.h>
#include <psp2/net/net.h>
#include <psp2/sysmodule.h>

#include "test.h"

static char text[64];

static void pton_case(int af, const char *s) {
    unsigned char out[16];
    for (int i = 0; i < 16; i++)
        out[i] = 0xEE;
    *sceNetErrnoLoc() = 77;
    const int r = sceNetInetPton(af, s, out);
    sceClibSnprintf(text, sizeof(text), "%02x%02x%02x%02x %02x%02x%02x%02x", out[0], out[1], out[2], out[3], out[4], out[5], out[6], out[7]);
    PRINTF(r, "pton %d [%s]: [%s]", af, s, text);
    PRINTF(*sceNetErrnoLoc(), "pton %d [%s]: errno", af, s);
}

static void ntop_case(int af, const unsigned char *in, unsigned int size, const char *what) {
    char out[64];
    for (int i = 0; i < 64; i++)
        out[i] = '#';
    out[63] = 0;
    *sceNetErrnoLoc() = 77;
    const char *r = sceNetInetNtop(af, in, out, size);
    PRINTF(r == out ? 1 : r == 0 ? 0 : -1, "ntop %d %s size %u: [%s]", af, what, size, out);
    PRINTF(*sceNetErrnoLoc(), "ntop %d %s size %u: errno", af, what, size);
}

static void strton_case(const char *s) {
    SceNetEtherAddr a = { { 0xEE, 0xEE, 0xEE, 0xEE, 0xEE, 0xEE } };
    *sceNetErrnoLoc() = 77;
    const int r = sceNetEtherStrton(s, &a);
    PRINTF(r, "strton [%s]: [%02x%02x%02x%02x%02x%02x]", s, a.data[0], a.data[1], a.data[2], a.data[3], a.data[4], a.data[5]);
    PRINTF(*sceNetErrnoLoc(), "strton [%s]: errno", s);
}

static void ntostr_case(unsigned int len) {
    const SceNetEtherAddr a = { { 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB } };
    char out[32];
    for (int i = 0; i < 32; i++)
        out[i] = '#';
    out[31] = 0;
    const int r = sceNetEtherNtostr(&a, out, len);
    PRINTF(r, "ntostr len %u: [%s]", len, out);
}

int main(void) {
    PRINT("load the net module", sceSysmoduleLoadModule(SCE_SYSMODULE_NET));
    pton_case(2, "1.2.3.4");
    ntostr_case(18);
    strton_case("01:23:45:67:89:ab");

    static char memory[0x20000];
    SceNetInitParam param = { .memory = memory, .size = sizeof(memory), .flags = 0 };
    PRINT("init", sceNetInit(&param));

    static const char *const v4[] = {
        "1.2.3.4", "0.0.0.0", "255.255.255.255", "1.2.3.0", "256.1.1.1", "1.2.3", "01.2.3.4", "1.2.3.04",
        " 1.2.3.4", "1.2.3.4 ", "1.2.3.4  ", "1.2.3.4\t", "1.2.3.4\n", "1.2.3.4 5", "1.2.3.4x", "1.2.3.4.5",
        "0x1.2.3.4", "1..3.4", "1.2.3.", ".1.2.3", "1.2.3.1234", "4294967295", "-1.2.3.4", "",
    };
    for (unsigned int i = 0; i < sizeof(v4) / sizeof(v4[0]); i++)
        pton_case(2, v4[i]);
    pton_case(24, "::1");
    pton_case(24, "::ffff:1.2.3.4");
    pton_case(30, "::1");
    pton_case(10, "::1");
    pton_case(99, "1.2.3.4");

    static const unsigned char addr[4] = { 192, 168, 0, 1 };
    static const unsigned char addr_max[4] = { 255, 255, 255, 255 };
    static const unsigned char addr6[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 };
    ntop_case(2, addr, 64, "192.168.0.1");
    ntop_case(2, addr, 12, "192.168.0.1");
    ntop_case(2, addr, 11, "192.168.0.1");
    ntop_case(2, addr_max, 16, "255.255.255.255");
    ntop_case(2, addr_max, 15, "255.255.255.255");
    ntop_case(24, addr6, 64, "::1");
    ntop_case(30, addr6, 64, "::1");
    ntop_case(10, addr6, 64, "::1");
    ntop_case(99, addr, 64, "192.168.0.1");

    strton_case("01:23:45:67:89:ab");
    strton_case("01:23:45:67:89:AB");
    strton_case("0A:0B:0C:0D:0E:0F");
    strton_case("ff:ff:ff:ff:ff:ff");
    strton_case("01-23-45-67-89-ab");
    strton_case("01.23.45.67.89.ab");
    strton_case("01 23 45 67 89 ab");
    strton_case("01x23y45z67w89vab");
    strton_case("01:23:45:67:89:abcd");
    strton_case("g1:23:45:67:89:ab");
    strton_case("zz:23:45:67:89:ab");
    ntostr_case(18);
    ntostr_case(17);
    ntostr_case(32);
    ntostr_case(0);

    PRINT("term", sceNetTerm());
    test_exit();
    return 0;
}
