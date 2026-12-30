// sceGxmCreateDeferredContext with a NULL output and vertex and fragment memory that overlap. The error is the one for
// this overlap, so the output is checked after it. gxm_deferred_context_null_output has NULL with nothing else wrong,
// and gxm_deferred_context_checks has the overlap with an output.
#include "deferred_context.h"

int main(void) {
    set_up();
    const int fault = OVERLAPS + 2;
    const SceGxmDeferredContextParams params = wrong_params(FAULT(fault));
    PRINTF(sceGxmCreateDeferredContext(&params, NULL), "NULL output, %s", fault_names[fault]);

    test_exit();
    return 0;
}
