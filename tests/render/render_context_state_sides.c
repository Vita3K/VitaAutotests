// Which draws use the state of one side of a triangle after it was set, with two sided drawing on: the same scenes as
// in render_context_state, with the states that the front and the back have for themselves, except for the ones of the
// stencil test. The other side keeps the first setting. context_state.h describes a line of the output.
#include <psp2/gxm.h>

#include "context_state.h"
#include "test.h"

#define FRONT_SIDE FRONT, SCE_GXM_TWO_SIDED_ENABLED
#define BACK_SIDE BACK, SCE_GXM_TWO_SIDED_ENABLED

static const struct context_state states[] = {
    { "front depth function", state_depth_function, FRONT_SIDE, NULL },
    { "back depth function", state_depth_function, BACK_SIDE, NULL },
    { "front depth write", state_depth_write, FRONT_SIDE, NULL },
    { "back depth write", state_depth_write, BACK_SIDE, NULL },
    { "front depth bias", state_depth_bias, FRONT_SIDE, NULL },
    { "back depth bias", state_depth_bias, BACK_SIDE, NULL },
    { "front polygon mode", state_polygon_mode, FRONT_SIDE, NULL },
    { "back polygon mode", state_polygon_mode, BACK_SIDE, NULL },
    { "front line width", state_line_width, FRONT_SIDE, state_lines },
    { "back line width", state_line_width, BACK_SIDE, state_lines },
    { "front fragment program enable", state_fragment_program_enable, FRONT_SIDE, NULL },
    { "back fragment program enable", state_fragment_program_enable, BACK_SIDE, NULL },
};

int main(void) {
    set_up_states();
    run_states(states, sizeof(states) / sizeof(*states));
    test_exit();
    return 0;
}
