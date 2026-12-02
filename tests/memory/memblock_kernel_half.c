// The memory block lookups over the addresses below 0x60000000, where no process maps memory. It
// calls sceKernelGetMemBlockInfoByAddr, sceKernelFindMemBlockByAddr with size 0 and with size 4,
// and sceKernelGetMemBlockInfoByRange with size 4 at every 1 MiB from 0x00100000 to 0x5FF00000,
// and at 0x5FFFF000 and 0x5FFFFFFC. For each call it prints the result at 0x00100000 and the first
// address whose result differs, or that none does.
//
// On a PS Vita TV on firmware 3.65 every call gives 0x80022007 at every address probed.
#include <psp2/kernel/sysmem.h>

#include "test.h"

#define MIB 0x100000

enum Call { INFO, FIND, FIND_SIZED, RANGE, CALLS };

static const char *const call_names[] = {
    "info by addr",
    "find by addr, size 0",
    "find by addr, size 4",
    "info by range, size 4",
};

static int call(enum Call c, SceUIntPtr address) {
    SceKernelMemBlockInfo info = { .size = sizeof(info) };
    switch (c) {
    case INFO:
        return sceKernelGetMemBlockInfoByAddr((void *)address, &info);
    case FIND:
        return sceKernelFindMemBlockByAddr((const void *)address, 0);
    case FIND_SIZED:
        return sceKernelFindMemBlockByAddr((const void *)address, 4);
    default:
        return sceKernelGetMemBlockInfoByRange((void *)address, 4, &info);
    }
}

static void probe(enum Call c) {
    const int first = call(c, MIB);
    PRINTF(first, "%s at 0x00100000", call_names[c]);
    SceUIntPtr differs = 0;
    for (SceUIntPtr address = 2 * MIB; address < 0x60000000 && !differs; address += MIB) {
        if (call(c, address) != first)
            differs = address;
    }
    static const SceUIntPtr ends[] = { 0x5FFFF000, 0x5FFFFFFC };
    for (unsigned i = 0; i < sizeof(ends) / sizeof(ends[0]) && !differs; i++) {
        if (call(c, ends[i]) != first)
            differs = ends[i];
    }
    if (differs)
        PRINTF(call(c, differs), "%s: the first address that differs is 0x%08X", call_names[c], (unsigned)differs);
    else
        PRINTF(1, "%s: the same up to 0x5FFFFFFC", call_names[c]);
}

int main(void) {
    for (int c = 0; c < CALLS; c++)
        probe((enum Call)c);
    test_exit();
    return 0;
}
