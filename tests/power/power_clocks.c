// The ScePower clock calls: what each clock reads at the start, then sets of each clock with the
// clock read back after each, then the configuration modes with every clock read after each.
//
// On a PS Vita TV on firmware 3.65 an app starts with the ARM at 333 MHz, the bus at 222, the GPU at
// 41 and the crossbar at 111. A set fails with 0x802B0000 under 1 or over 444 for the ARM, 222 for
// the bus and the GPU and 166 for the crossbar, and changes no other clock. The ARM reads 333 for
// anything set up to 333 and the frequency set above it, the bus always reads 222, the GPU rounds up
// to 41, 55, 83, 111, 166 or 222, and the crossbar reads 111 for anything set up to 111 and the
// frequency set above it. Configuration mode 0x80 sets the ARM to 333 and the GPU and the crossbar
// to 111, modes 0x800 and 0x10880 set the ARM to 333 and the GPU and the crossbar to 166, and any
// other mode fails with 0x802B0000.
#include <psp2/kernel/clib.h>
#include <psp2/power.h>

#include "test.h"

typedef int (*Set)(int);
typedef int (*Get)(void);

static void clocks(const char *what) {
    PRINTF(scePowerGetArmClockFrequency(), "%s: arm", what);
    PRINTF(scePowerGetBusClockFrequency(), "%s: bus", what);
    PRINTF(scePowerGetGpuClockFrequency(), "%s: gpu", what);
    PRINTF(scePowerGetGpuXbarClockFrequency(), "%s: xbar", what);
}

static void sweep(const char *name, Set set, Get get, const int *values, int count) {
    for (int i = 0; i < count; i++) {
        PRINTF(set(values[i]), "set %s %d", name, values[i]);
        PRINTF(get(), "set %s %d: reads", name, values[i]);
    }
}

#define SWEEP(name, set, get, ...)                                         \
    do {                                                                    \
        static const int values[] = { __VA_ARGS__ };                        \
        sweep(name, set, get, values, sizeof(values) / sizeof(values[0]));  \
        clocks("after the " name " sweep");                                \
    } while (0)

static void mode(int value) {
    char what[48];
    sceClibSnprintf(what, sizeof(what), "configuration mode 0x%x", value);
    PRINTF(scePowerSetConfigurationMode(value), "%s", what);
    clocks(what);
}

int main(void) {
    clocks("at start");
    SWEEP("arm", scePowerSetArmClockFrequency, scePowerGetArmClockFrequency,
          0, -1, 1, 41, 222, 333, 334, 364, 399, 400, 443, 444, 445, 10000, 333);
    SWEEP("bus", scePowerSetBusClockFrequency, scePowerGetBusClockFrequency,
          0, -1, 1, 111, 222, 223, 222);
    SWEEP("gpu", scePowerSetGpuClockFrequency, scePowerGetGpuClockFrequency,
          0, -1, 1, 41, 42, 55, 56, 83, 84, 111, 112, 166, 167, 221, 222, 223, 111);
    SWEEP("xbar", scePowerSetGpuXbarClockFrequency, scePowerGetGpuXbarClockFrequency,
          0, -1, 1, 110, 111, 112, 165, 166, 167, 111);

    PRINT("set arm 444", scePowerSetArmClockFrequency(444));
    PRINT("set gpu 41", scePowerSetGpuClockFrequency(41));
    mode(0x80);
    mode(0x800);
    PRINT("set gpu 41 in mode 0x800", scePowerSetGpuClockFrequency(41));
    clocks("after gpu 41 in mode 0x800");
    mode(0x10880);
    mode(0);
    mode(1);
    mode(0x880);
    mode(0x10800);
    mode(0x80);

    test_exit();
    return 0;
}
