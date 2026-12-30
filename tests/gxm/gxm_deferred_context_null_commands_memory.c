// sceGxmCreateDeferredContext with NULL and a size for the memory for commands, with nothing else wrong.
// gxm_deferred_context_null_commands_memory_checks has it together with other wrong parameters.
#include "deferred_context.h"

int main(void) {
    start_libgxm();
    SceGxmDeferredContextParams params = valid_params();
    set_memory(&params, COMMANDS, NULL, SMALLEST);
    create("NULL commands memory", &params);

    test_exit();
    return 0;
}
