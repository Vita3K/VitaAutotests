// sceClibSnprintf's %f, %e and %g, for values at the edges of the decimal digit counts and of the
// powers of two, small values, negative ones, and then precisions, flags, infinities, NaN, -0, a
// denormal and the largest double. Each value prints its bits and its three conversions.
//
// On a PS Vita TV on firmware 3.65 the exponent of a value from 10^4 up to 2^14, from 10^8 up to
// 2^27, from 10^12 up to 2^40 and so on, up to 10^20, is one too small, and the conversions lose the
// leading 1 of such a value: 10000 gives 0.000000 and 0.000000e-04, 10001 gives 1.000000, 12345.678
// gives 2345.678000 and 2.345678e+03, and 1e20 gives 0000000000000.000000 and 0.000000e+12.
// Values just under and over those ranges, like 9999 and 16384, are right. The largest double
// gives 315 characters, and 24 significant digits followed by zeros. %g keeps the zeros up to the
// place of its first digit, so 10000 gives 0.0000, and a denormal gives 0.000000e-308. %G isn't
// supported, as format shows.
#include <psp2/kernel/clib.h>

#include "test.h"

#pragma GCC diagnostic ignored "-Wformat"

// Values whose digits past the 16th differ from the nearest decimal, like 1e25, are left out
static char out[96];

static void both(double v) {
    char f[96];
    sceClibSnprintf(f, sizeof(f), "%f", v);
    sceClibSnprintf(out, sizeof(out), "%e", v);
    char g[96];
    sceClibSnprintf(g, sizeof(g), "%g", v);
    unsigned long long bits;
    __builtin_memcpy(&bits, &v, 8);
    PRINTF(0, "%08x%08x f[%s] e[%s] g[%s]", (unsigned)(bits >> 32), (unsigned)bits, f, out, g);
}

int main(void) {
    static const double values[] = {
        1, 2, 7, 8, 9, 9.5, 10, 11, 15, 16, 17, 31, 32, 63, 64, 99, 99.5, 100, 101, 127, 128, 999, 1000, 1001,
        1023, 1024, 4095, 4096, 8191, 8192, 9999, 10000, 10001, 12345.678, 16383, 16384, 32767, 32768,
        65535, 65536, 99999, 100000, 131071, 131072, 999999, 1000000, 1048575, 1048576, 9999999, 10000000,
        16777215, 16777216, 99999999, 100000000, 999999999, 1000000000, 2147483647, 2147483648.0,
        4294967295.0, 4294967296.0, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18,
        1e19, 1e20, 1e21, 1e30, 1.8e19, 1.9e19, 2e19,
        0.5, 0.1, 0.09, 0.01, 0.001, 0.0001, 0.00001, 0.000001, 1e-7, 1e-10, 1e-20, 0.25, 0.125, 0.0625,
        0.9, 0.99, 0.999999, 0.9999999, 1.0000005, 2.5, 3.5, 0.5e-6, 1.5e-6, -1, -12345.678, -0.5,
    };
    for (unsigned i = 0; i < sizeof(values) / sizeof(values[0]); i++)
        both(values[i]);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%.0e", 12345.678), "%%.0e 12345.678 [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%.10e", 1.25), "%%.10e 1.25 [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%.10f", 1.25), "%%.10f 1.25 [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%.20f", 0.1), "%%.20f 0.1 [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%.3g", 12345.678), "%%.3g 12345.678 [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%.10g", 12345.678), "%%.10g 12345.678 [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%#g", 1.5), "%%#g 1.5 [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%#.0f", 1.0), "%%#.0f 1 [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%#.0e", 1.0), "%%#.0e 1 [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%+e", 1.0), "%%+e 1 [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "% f", 1.0), "%% f 1 [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%015.3f", -2.5), "%%015.3f -2.5 [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%-12e|", 1.0), "%%-12e 1 [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%F", 1.0), "%%F 1 [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%f %f", __builtin_inf(), -__builtin_inf()), "%%f inf [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%f %e %g", __builtin_nan(""), __builtin_nan(""), __builtin_nan("")), "%%f nan [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%e %g", __builtin_inf(), __builtin_inf()), "%%e inf [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%f", -0.0), "%%f -0 [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%e", 5e-324), "%%e denormal [%s]", out);
    PRINTF(sceClibSnprintf(out, sizeof(out), "%f", 1.7976931348623157e308), "%%f max [%s]", out);
    test_exit();
    return 0;
}
