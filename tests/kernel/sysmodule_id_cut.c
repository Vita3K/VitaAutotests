// How the sysmodule calls read their id argument, with the network module (id 1) as the module that
// loads. The cases:
// - the public calls with ids whose upper 16 bits are set, and with ids that are no module
// - the Internal calls with public ids, with bit 30 set and with the upper bits of a public id set
// - the Internal calls with an option block of a flags word and a result pointer, with an
//   internal id that is not loaded and with a public id that is, and with no option block
//
// On a PS Vita TV on firmware 3.65 the public calls keep only the low 16 bits of the id, so 0x10001
// and 0x80000001 name the network module and the module counts them as loads of it. 0x10000 and
// 0x1FFFF name no module and give 0x805A1000. The Internal calls take a public id too and set bit 30
// themselves, so an id of 1 or 0x40000001 loads the network module, and one of 0x10001 names it by
// its low 16 bits. The WithArg calls read the option block first, so with none they give
// 0x80022005. They give 0x805A10FE when its flags word is not 0 for an unload and has bits other
// than 0x10 for a load, before they look at the id. With flags 0 a public id loads and unloads like
// the call without arguments, and an internal id that was never loaded gives 0x805A1001 on unload
// and on the IsLoaded check.
#include <psp2/sysmodule.h>

#include "test.h"

// The calls with a full 32 bit id, since the header types it as a 16 bit enum.
// The WithArg calls take an option block with a flags word and a result pointer
// as the fourth argument.
int id_is_loaded(unsigned int id) __asm__("sceSysmoduleIsLoaded");
int id_load(unsigned int id) __asm__("sceSysmoduleLoadModule");
int id_unload(unsigned int id) __asm__("sceSysmoduleUnloadModule");
int id_is_loaded_internal(unsigned int id) __asm__("sceSysmoduleIsLoadedInternal");
int id_load_internal(unsigned int id) __asm__("sceSysmoduleLoadModuleInternal");
int id_unload_internal(unsigned int id) __asm__("sceSysmoduleUnloadModuleInternal");
int with_arg_load_opt(unsigned int id, SceSize args, void *argp,
                      const SceSysmoduleOpt *opt) __asm__("sceSysmoduleLoadModuleInternalWithArg");
int with_arg_unload_opt(unsigned int id, SceSize args, void *argp,
                        const SceSysmoduleOpt *opt) __asm__("sceSysmoduleUnloadModuleInternalWithArg");

static int with_arg_load(unsigned int id, int flags) {
    int result = 0;
    const SceSysmoduleOpt opt = { .flags = flags, .result = &result };
    return with_arg_load_opt(id, 0, NULL, &opt);
}

static int with_arg_unload(unsigned int id, int flags) {
    int result = 0;
    const SceSysmoduleOpt opt = { .flags = flags, .result = &result };
    return with_arg_unload_opt(id, 0, NULL, &opt);
}

#define NET 1

int main(void) {
    // The public calls cut the id to 16 bits
    PRINT("is loaded 0x10001", id_is_loaded(0x10001));
    PRINT("is loaded 0x80000001", id_is_loaded(0x80000001));
    PRINT("is loaded 0x10000", id_is_loaded(0x10000));
    PRINT("is loaded 0x1FFFF", id_is_loaded(0x1FFFF));
    PRINT("unload 0x10001 while not loaded", id_unload(0x10001));
    PRINT("load 0x10001", id_load(0x10001));
    PRINT("is loaded 1", id_is_loaded(NET));
    PRINT("is loaded 0x80000001 after the load", id_is_loaded(0x80000001));
    PRINT("load 0x80000001", id_load(0x80000001));
    PRINT("unload 0x10001", id_unload(0x10001));
    PRINT("is loaded 1 after one unload", id_is_loaded(NET));
    PRINT("unload 0x80000001", id_unload(0x80000001));
    PRINT("is loaded 1 after two unloads", id_is_loaded(NET));
    PRINT("load 0x10000", id_load(0x10000));
    PRINT("unload 0x1FFFF", id_unload(0x1FFFF));

    // The Internal calls with public ids
    PRINT("internal is loaded 0x10001", id_is_loaded_internal(0x10001));
    PRINT("internal load 1", id_load_internal(NET));
    PRINT("internal is loaded 0x40000001", id_is_loaded_internal(0x40000001));
    PRINT("is loaded 1 after the internal load", id_is_loaded(NET));
    PRINT("internal load 0x40000001", id_load_internal(0x40000001));
    PRINT("internal unload 0x10001", id_unload_internal(0x10001));
    PRINT("internal unload 1", id_unload_internal(NET));
    PRINT("internal is loaded 1 after two unloads", id_is_loaded_internal(NET));

    // The Internal calls with an argument block, first the flags check with
    // nothing loaded
    PRINT("with arg load 0x80000001 flags 1", with_arg_load(0x80000001, 1));
    PRINT("with arg load 0x80000001 flags 0x20", with_arg_load(0x80000001, 0x20));
    PRINT("with arg load 0x80000001 flags 0x100", with_arg_load(0x80000001, 0x100));
    PRINT("with arg load 1 flags 0x20", with_arg_load(NET, 0x20));
    PRINT("internal is loaded 0x80000001", id_is_loaded_internal(0x80000001));
    PRINT("with arg unload 0x80000001 flags 1", with_arg_unload(0x80000001, 1));
    PRINT("with arg unload 0x80000001 flags 0x10", with_arg_unload(0x80000001, 0x10));
    PRINT("with arg unload 0x80000001 flags 0", with_arg_unload(0x80000001, 0));

    // No option block
    PRINT("with arg load 1 with no option block", with_arg_load_opt(NET, 0, NULL, NULL));
    PRINT("with arg unload 1 with no option block", with_arg_unload_opt(NET, 0, NULL, NULL));

    // A public id through the WithArg calls
    PRINT("with arg load 1 flags 0", with_arg_load(NET, 0));
    PRINT("is loaded 1 after the with arg load", id_is_loaded(NET));
    PRINT("with arg unload 1 flags 1", with_arg_unload(NET, 1));
    PRINT("is loaded 1 after the refused unload", id_is_loaded(NET));
    PRINT("with arg unload 1 flags 0", with_arg_unload(NET, 0));
    PRINT("is loaded 1 after the with arg unload", id_is_loaded(NET));
    PRINT("with arg unload 1 flags 0 again", with_arg_unload(NET, 0));

    // Whatever a failed prediction left loaded
    for (int i = 0; i < 8 && id_is_loaded(NET) == 0; i++)
        id_unload(NET);

    test_exit();
    return 0;
}
