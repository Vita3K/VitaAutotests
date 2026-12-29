// Draws without a vertex program or without a fragment program.
//
// sceGxmSetVertexProgram and sceGxmSetFragmentProgram take NULL. Until the program is set again, every
// draw fails and draws nothing, and its default uniform buffer can't be reserved. The test draws with both
// programs, without each one of them, and with it again, first with uniform buffers of the context and
// then with precomputed states, which have uniforms of their own but don't replace a program.
#include "draw_steps.h"

int main(void) {
    set_up_steps();

    int no_vertex_program, no_fragment_program, error = 0;
    begin_steps("programs");
    sceGxmSetVertexProgram(render_context, step_vertex_program);
    sceGxmSetFragmentProgram(render_context, step_fragment_program);
    error |= reserve_vertex_uniforms();
    error |= reserve_fragment_uniforms();
    draw_step("both programs");
    sceGxmSetVertexProgram(render_context, NULL);
    no_vertex_program = reserve_vertex_uniforms();
    draw_step("no vertex program");
    sceGxmSetVertexProgram(render_context, step_vertex_program);
    error |= reserve_vertex_uniforms();
    draw_step("vertex program again");
    sceGxmSetFragmentProgram(render_context, NULL);
    no_fragment_program = reserve_fragment_uniforms();
    draw_step("no fragment program");
    sceGxmSetFragmentProgram(render_context, step_fragment_program);
    error |= reserve_fragment_uniforms();
    draw_step("fragment program again");
    end_steps("programs");
    PRINT("reserve the uniforms of a program", error);
    PRINT("reserve vertex uniforms without a program", no_vertex_program);
    PRINT("reserve fragment uniforms without a program", no_fragment_program);

    static SceGxmPrecomputedVertexState vertex_state;
    static SceGxmPrecomputedFragmentState fragment_state;
    PRINT("make the states", make_step_states(&vertex_state, &fragment_state));
    begin_steps("states");
    sceGxmSetPrecomputedVertexState(render_context, &vertex_state);
    sceGxmSetPrecomputedFragmentState(render_context, &fragment_state);
    sceGxmSetVertexProgram(render_context, step_vertex_program);
    sceGxmSetFragmentProgram(render_context, step_fragment_program);
    draw_step("states, both programs");
    sceGxmSetVertexProgram(render_context, NULL);
    draw_step("states, no vertex program");
    sceGxmSetVertexProgram(render_context, step_vertex_program);
    sceGxmSetFragmentProgram(render_context, NULL);
    draw_step("states, no fragment program");
    sceGxmSetFragmentProgram(render_context, step_fragment_program);
    draw_step("states, both programs again");
    end_steps("states");
    test_exit();
    return 0;
}
