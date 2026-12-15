// Whether a refused WithArg load or unload writes the caller's result word. The result word is set
// to 0xBEEF before each call. The cases:
// - a load with the flags word 1 and the network module: the return code, then the result word
// - an unload with the flags word 0x10 and the network module: the return code, then the result
//   word
// - a load and an unload of an id that names no module: the return code and the result word after
//   each
// - a load with the flags word 1 and no result pointer in the option block: the return code only.
//   Last, because it passes a NULL pointer.
//
// On a PS Vita TV on firmware 3.65 the bad flags give 0x805A10FE and the id with no module gives
// 0x805A1000 (INVALID_VALUE). Each refused call still writes 0 to the result word. The load with no
// result pointer gives 0x805A10FE.
#include <psp2/sysmodule.h>

#include "test.h"

// The WithArg calls with a full 32 bit id and an option block with a flags word and a result pointer,
// as the fourth argument. The header types the id as an enum, so the calls are declared here.
int with_arg_load_opt(unsigned int id, SceSize args, void *argp,
                      const SceSysmoduleOpt *opt) __asm__("sceSysmoduleLoadModuleInternalWithArg");
int with_arg_unload_opt(unsigned int id, SceSize args, void *argp,
                        const SceSysmoduleOpt *opt) __asm__("sceSysmoduleUnloadModuleInternalWithArg");

// Loads with the option block's result pointer set to result, which may be NULL
static int with_arg_load(unsigned int id, int flags, int *result) {
    const SceSysmoduleOpt opt = { .flags = flags, .result = result };
    return with_arg_load_opt(id, 0, NULL, &opt);
}

// Unloads with the option block's result pointer set to result, which may be NULL
static int with_arg_unload(unsigned int id, int flags, int *result) {
    const SceSysmoduleOpt opt = { .flags = flags, .result = result };
    return with_arg_unload_opt(id, 0, NULL, &opt);
}

#define NET 1
#define NO_MODULE 0x56
#define BEFORE 0xBEEF

int main(void) {
    int result = BEFORE;
    PRINT("with arg load 1 flags 1", with_arg_load(NET, 1, &result));
    PRINT("result after the refused load", result);

    result = BEFORE;
    PRINT("with arg unload 1 flags 0x10", with_arg_unload(NET, 0x10, &result));
    PRINT("result after the refused unload", result);

    result = BEFORE;
    PRINT("with arg load of an id with no module", with_arg_load(NO_MODULE, 0, &result));
    PRINT("result after the load of an id with no module", result);

    result = BEFORE;
    PRINT("with arg unload of an id with no module", with_arg_unload(NO_MODULE, 0, &result));
    PRINT("result after the unload of an id with no module", result);

    // No result pointer, so the refused load has no word to write
    PRINT("with arg load 1 flags 1 and no result pointer", with_arg_load(NET, 1, NULL));

    test_exit();
    return 0;
}
