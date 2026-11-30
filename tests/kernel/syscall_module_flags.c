// The flags checks of the module manager's start, stop, stop and unload, open
// and close syscalls, called through the syscalls with the block libkernel
// builds. syscall_module_checks has the flag 1, this has others. The cases:
// - start, stop and stop and unload of a started module with the flags 0x20,
// 0x8000000 and
//   0x80000000
// - close of a loaded module with the flags 0x1, and of an unknown module with
// and without flags
// - open with flags that are not 0, 0x10 or 0x100000, before and after a path
// that does not exist probe_module counts the runs of its start and stop
// functions.
//
// On a PS Vita TV on firmware 3.65 start, stop, stop and unload and close give
// 0x8002000A for any flag, run no function and leave the module as it was.
// Close of an unknown module gives 0x80024501 with or without flags, since the
// module id is checked before the flags. Open gives 0x8002000A for the flags
// 0x1, 0x20 and 0x8000000 even with a path that does not exist, since it checks
// the flags before it reads the path.
#include <psp2/kernel/modulemgr.h>

#include "probe_module/probe_module.h"
#include "syscalls.h"
#include "test.h"

#define MODULE_PATH "app0:probe_module.suprx"

static ModuleProbe probe;
static ModuleArgs args = {&probe};

static const unsigned int flag_values[] = {0x20, 0x8000000, 0x80000000};

int main(void) {
    int status = 0xDEAD;
    ModuleCallBlock block = {0, NULL, &status};

    // The result of every refused call and the runs after it are kept to print
    // later
    int start_results[3], stop_results[3], unload_results[3], start_runs[3], stop_runs[3], unload_runs[3];

    const SceUID module = syscall_load_start_module(MODULE_PATH, sizeof(args), &args, &block);
    PRINT("load and start", test_created(module));
    const int runs_after_start = probe.runs;
    PRINT("load and start: runs", runs_after_start);

    for (int i = 0; i < 3; i++) {
        ModuleCallBlock flags = {flag_values[i], NULL, &status};
        start_results[i] = syscall_start_module(module, sizeof(args), &args, &flags);
        start_runs[i] = probe.runs;
        stop_results[i] = syscall_stop_module(module, sizeof(args), &args, &flags);
        stop_runs[i] = probe.runs;
        unload_results[i] = syscall_stop_unload_module(module, sizeof(args), &args, &flags);
        unload_runs[i] = probe.runs;
    }
    for (int i = 0; i < 3; i++) {
        PRINTF(start_results[i], "start with flags 0x%X", flag_values[i]);
        PRINTF(start_runs[i], "start with flags 0x%X: runs", flag_values[i]);
        PRINTF(stop_results[i], "stop with flags 0x%X", flag_values[i]);
        PRINTF(stop_runs[i], "stop with flags 0x%X: runs", flag_values[i]);
        PRINTF(unload_results[i], "stop and unload with flags 0x%X", flag_values[i]);
        PRINTF(unload_runs[i], "stop and unload with flags 0x%X: runs", flag_values[i]);
    }

    // Close of the module while it is loaded
    ModuleCallBlock flag_1 = {0x1, NULL, &status};
    PRINT("close with flags 0x1", syscall_close_module(module, sizeof(args), &args, &flag_1));
    ModuleCallBlock flag_20 = {0x20, NULL, &status};
    PRINT("close with flags 0x20", syscall_close_module(module, sizeof(args), &args, &flag_20));

    // The module is still there to stop and unload
    status = 0xDEAD;
    const int unload = syscall_stop_unload_module(module, sizeof(args), &args, &block);
    const int runs_after_unload = probe.runs;
    PRINT("stop and unload", unload);
    PRINT("stop and unload: runs", runs_after_unload);

    // An unknown module with and without flags
    PRINT("close of an unknown module", syscall_close_module(0x7FFFFFF1, 0, NULL, &block));
    PRINT("close of an unknown module with flags 0x1", syscall_close_module(0x7FFFFFF1, 0, NULL, &flag_1));
    PRINT("close of an unknown module with flags 0x20", syscall_close_module(0x7FFFFFF1, 0, NULL, &flag_20));

    // Open with flags it refuses
    ModuleCallBlock flag_8000000 = {0x8000000, NULL, &status};
    PRINT("open with flags 0x1", syscall_open_module(MODULE_PATH, 0, NULL, &flag_1));
    PRINT("open with flags 0x20", syscall_open_module(MODULE_PATH, 0, NULL, &flag_20));
    PRINT("open with flags 0x8000000", syscall_open_module(MODULE_PATH, 0, NULL, &flag_8000000));
    PRINT("open of a missing path with flags 0x20", syscall_open_module("app0:no_such_module.suprx", 0, NULL, &flag_20));

    test_exit();
    return 0;
}
