// The flags word of the WithArg load and unload calls, next to a bad module ID. The cases:
// - a load with the invalid public ID 0x56 and flags 1, then with flags 0
// - an unload with the same ID and flags 0x10, then with flags 0
// - a load of the network module with flags 0x10, and whether it is loaded after it
// - a load of the network module with flags 0x11, and whether it is loaded after it
// - an unload of the network module with flags 0, and whether it is loaded after it
//
// On a PS Vita TV on firmware 3.65 the bad flags give 0x805A10FE for the invalid ID, and with flags
// 0 the invalid ID gives 0x805A1000 (INVALID_VALUE), so the flags are checked first. The load of
// the network module with flags 0x10 works. The load with flags 0x11 gives 0x805A10FE and the
// module stays loaded. The unload works, and the module is then reported as 0x805A1001 (UNLOADED).
#include <psp2/sysmodule.h>

#include "test.h"

int with_arg_load_opt(unsigned int id, SceSize args, void *argp,
                      const SceSysmoduleOpt *opt) __asm__("sceSysmoduleLoadModuleInternalWithArg");
int with_arg_unload_opt(unsigned int id, SceSize args, void *argp,
                        const SceSysmoduleOpt *opt) __asm__("sceSysmoduleUnloadModuleInternalWithArg");

// The argument block is never read, since every call passes a size of 0, but it is not NULL
static char no_args[1];

static int with_arg_load(unsigned int id, int flags) {
    int result = 0;
    const SceSysmoduleOpt opt = { .flags = flags, .result = &result };
    return with_arg_load_opt(id, 0, no_args, &opt);
}

static int with_arg_unload(unsigned int id, int flags) {
    int result = 0;
    const SceSysmoduleOpt opt = { .flags = flags, .result = &result };
    return with_arg_unload_opt(id, 0, no_args, &opt);
}

// The first public ID past the valid range, which ends at 0x55
#define INVALID_ID 0x56

int main(void) {
    const unsigned int net = SCE_SYSMODULE_NET;

    // The flags are checked before the ID, so a bad flags word wins over an invalid ID
    PRINT("with arg load invalid id flags 1", with_arg_load(INVALID_ID, 1));
    PRINT("with arg load invalid id flags 0", with_arg_load(INVALID_ID, 0));
    PRINT("with arg unload invalid id flags 0x10", with_arg_unload(INVALID_ID, 0x10));
    PRINT("with arg unload invalid id flags 0", with_arg_unload(INVALID_ID, 0));

    // The load flag 0x10 is accepted on its own, and 0x11 is refused because of its other bit
    PRINT("with arg load net flags 0x10", with_arg_load(net, 0x10));
    PRINT("is loaded net after the load with flags 0x10", sceSysmoduleIsLoaded(SCE_SYSMODULE_NET));
    PRINT("with arg load net flags 0x11", with_arg_load(net, 0x11));
    PRINT("is loaded net after the refused load", sceSysmoduleIsLoaded(SCE_SYSMODULE_NET));

    // One unload takes the load count to 0
    PRINT("with arg unload net flags 0", with_arg_unload(net, 0));
    PRINT("is loaded net after the unload", sceSysmoduleIsLoaded(SCE_SYSMODULE_NET));

    // Whatever a failed check left loaded
    for (int i = 0; i < 8 && sceSysmoduleIsLoaded(SCE_SYSMODULE_NET) == 0; i++)
        sceSysmoduleUnloadModule(SCE_SYSMODULE_NET);

    test_exit();
    return 0;
}
