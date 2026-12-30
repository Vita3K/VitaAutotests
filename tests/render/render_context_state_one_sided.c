// The states of the back of a triangle change nothing while two sided drawing is off, both sides have the states of the
// front then. The scenes are the same as in render_context_state, so each picture is the first one: AAAA.
// context_state.h describes a line of the output.
#include <psp2/gxm.h>

#include "context_state.h"
#include "test.h"

#define NO_BACK_SIDE BACK, SCE_GXM_TWO_SIDED_DISABLED

static const struct context_state states[] = {
    { "back depth function", state_depth_function, NO_BACK_SIDE, NULL },
    { "back depth write", state_depth_write, NO_BACK_SIDE, NULL },
    { "back depth bias", state_depth_bias, NO_BACK_SIDE, NULL },
    { "back polygon mode", state_polygon_mode, NO_BACK_SIDE, NULL },
    { "back line width", state_line_width, NO_BACK_SIDE, state_lines },
    { "back fragment program enable", state_fragment_program_enable, NO_BACK_SIDE, NULL },
    { "back stencil function", state_stencil_function, NO_BACK_SIDE, NULL },
    { "back stencil operation", state_stencil_operation, NO_BACK_SIDE, NULL },
    { "back stencil ref", state_stencil_ref, NO_BACK_SIDE, state_replace_stencil },
    { "back stencil compare mask", state_stencil_compare_mask, NO_BACK_SIDE, state_compare_with_one },
    { "back stencil write mask", state_stencil_write_mask, NO_BACK_SIDE, state_replace_stencil },
};

int main(void) {
    set_up_states();
    run_states(states, sizeof(states) / sizeof(*states));
    test_exit();
    return 0;
}
