// The libc time of day call with a NULL time value or a NULL zone. The cases, in this order:
// - both outputs, then the time value alone with a NULL zone, each with the result and whether the
//   output that is not NULL was written
// - the zone alone with a NULL time value, and both NULL, last, since a NULL pointer may crash an
//   implementation that does not check it
//
// On a PS Vita TV on firmware 3.65 every call returns 0, and each output that is not NULL is
// written, also when the other one is NULL.
#include <string.h>

#include <psp2/kernel/processmgr.h>

#include "test.h"

// The marker a call would leave behind if it did not write its output
#define MARKER 0x7E

int main(void) {
    SceKernelTimeval tv;
    SceKernelTimezone tz;

    // Both outputs
    memset(&tv, MARKER, sizeof(tv));
    memset(&tz, MARKER, sizeof(tz));
    PRINT("both outputs", sceKernelLibcGettimeofday(&tv, &tz));
    PRINTF(tv.sec != 0x7E7E7E7E, "tv written");
    PRINTF(tz.value != 0x7E7E7E7E7E7E7E7E, "tz written");

    // The time value alone, with a NULL zone
    memset(&tv, MARKER, sizeof(tv));
    PRINT("tz NULL", sceKernelLibcGettimeofday(&tv, NULL));
    PRINTF(tv.sec != 0x7E7E7E7E, "tv written with tz NULL");

    // The zone alone, with a NULL time value
    memset(&tz, MARKER, sizeof(tz));
    PRINT("tv NULL", sceKernelLibcGettimeofday(NULL, &tz));
    PRINTF(tz.value != 0x7E7E7E7E7E7E7E7E, "tz written with tv NULL");

    // Both NULL
    PRINT("both NULL", sceKernelLibcGettimeofday(NULL, NULL));

    test_exit();
    return 0;
}
