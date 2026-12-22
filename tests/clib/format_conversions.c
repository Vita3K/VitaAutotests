// sceClibSnprintf's %p, %a, %% and %c and %s with flags and widths, and widths and precisions from
// the argument list.
//
// On a PS Vita TV on firmware 3.65 %p gives 0x and the lowercase hex digits of the pointer, 0x0 for
// NULL, with zeros after the 0x for the 0 flag and at least as many digits as the precision, and
// %P isn't supported. %a gives the hex fraction without its trailing zeros, or cut off at the
// precision without rounding, and a denormal gets a leading 0 and the exponent -1022. %% takes a
// width, and the 0 flag pads %%, %c and %s with zeros. A negative precision from the list is taken
// as if it were left out. %.0a ends the app, so it isn't here.
#include <psp2/kernel/clib.h>

#include "test.h"

#pragma GCC diagnostic ignored "-Wformat"
#pragma GCC diagnostic ignored "-Wformat-extra-args"

static char out[96];

#define FORMAT(...) PRINTF(sceClibSnprintf(out, sizeof(out), __VA_ARGS__), "%s gives [%s]", #__VA_ARGS__, out)

int main(void) {
    FORMAT("%p", (void *)0);
    FORMAT("%p", (void *)0x1234);
    FORMAT("%p", (void *)0x81234ABC);
    FORMAT("%p", (void *)0xFFFFFFFF);
    FORMAT("%10p|", (void *)0x1234);
    FORMAT("%-10p|", (void *)0x1234);
    FORMAT("%010p", (void *)0x1234);
    FORMAT("%#p", (void *)0x1234);
    FORMAT("%.8p", (void *)0x1234);
    FORMAT("%P", (void *)0x1234);
    FORMAT("%a", 1.0);
    FORMAT("%a", 1.5);
    FORMAT("%a", 0.1);
    FORMAT("%a", -2.0);
    FORMAT("%a", 0.0);
    FORMAT("%a", 1e300);
    FORMAT("%a", 5e-324);
    FORMAT("%a", 3.0);
    FORMAT("%.2a", 1.0);
    FORMAT("%.1a", 1.96875);
    FORMAT("%A", 1.5);
    FORMAT("%10a|", 1.0);
    FORMAT("%-10a|", 1.0);
    FORMAT("%010a", 1.0);
    FORMAT("%+a", 1.0);
    FORMAT("%#a", 1.0);
    FORMAT("%a %a", __builtin_inf(), __builtin_nan(""));
    FORMAT("%5%");
    FORMAT("%-5%|");
    FORMAT("%05%");
    FORMAT("%.3%");
    FORMAT("%+%");
    FORMAT("%l%");
    FORMAT("%5c|", 'x');
    FORMAT("%-5c|", 'x');
    FORMAT("%05c", 'x');
    FORMAT("%c", 0x141);
    FORMAT("%5s|", "ab");
    FORMAT("%05s", "ab");
    FORMAT("%-5s|", "ab");
    FORMAT("%.1s", "ab");
    FORMAT("%*d", 5, 1);
    FORMAT("%-*d|", 5, 1);
    FORMAT("%*d|", -5, 1);
    FORMAT("%.*d", 3, 1);
    FORMAT("%.*d", -3, 1);
    test_exit();
    return 0;
}
