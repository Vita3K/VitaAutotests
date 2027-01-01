// Which of the reserved default uniform buffers a draw uses.
//
// Setting the same program again keeps a buffer that a draw has used, and drops one that was only reserved. So each
// part reserves buffers, draws, sets both programs again and draws once more without new buffers. The last draw of most
// parts has a new one for the program that lost its buffer.
//
// A draw uses the buffer of the fragment program first and then that of the vertex program. It stops at the first one
// that is missing, and uses none when it's refused before that, because it has no fragment program or tests the stencil
// in a scene without a stencil surface. A program that is switched off or has a precomputed state doesn't use its
// buffer. The buffers of the context are yellow, and the ones of the states are green.
#include "draw_steps.h"

static int error;

static void set_programs(void) {
    sceGxmSetVertexProgram(render_context, step_vertex_program);
    sceGxmSetFragmentProgram(render_context, step_fragment_program);
}

static void reserve_both(void) {
    error |= reserve_vertex_uniforms();
    error |= reserve_fragment_uniforms();
}

static void set_stencil_function(SceGxmStencilFunc func) {
    sceGxmSetFrontStencilFunc(render_context, func, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                              SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
}

int main(void) {
    set_up_steps();
    static SceGxmPrecomputedVertexState vertex_state;
    static SceGxmPrecomputedFragmentState fragment_state;
    PRINT_NEEDED(make_step_states(&vertex_state, &fragment_state), "make the states");

    begin_steps("both");
    set_programs();
    reserve_both();
    draw_step("both");
    set_programs();
    draw_step("both, again");
    end_steps("both");

    begin_steps("no fragment uniforms");
    error |= reserve_vertex_uniforms();
    draw_step("no fragment uniforms");
    set_programs();
    error |= reserve_fragment_uniforms();
    draw_step("no fragment uniforms, again with some");
    error |= reserve_vertex_uniforms();
    draw_step("no fragment uniforms, again with both");
    end_steps("no fragment uniforms");

    begin_steps("no vertex uniforms");
    error |= reserve_fragment_uniforms();
    draw_step("no vertex uniforms");
    set_programs();
    error |= reserve_vertex_uniforms();
    draw_step("no vertex uniforms, again with some");
    end_steps("no vertex uniforms");

    begin_steps("no fragment program");
    reserve_both();
    sceGxmSetFragmentProgram(render_context, NULL);
    draw_step("no fragment program");
    set_programs();
    error |= reserve_fragment_uniforms();
    draw_step("no fragment program, again with fragment uniforms");
    error |= reserve_vertex_uniforms();
    draw_step("no fragment program, again with both");
    end_steps("no fragment program");

    begin_steps("stencil test");
    reserve_both();
    set_stencil_function(SCE_GXM_STENCIL_FUNC_EQUAL);
    draw_step("stencil test");
    set_programs();
    set_stencil_function(SCE_GXM_STENCIL_FUNC_ALWAYS);
    draw_step("stencil test, again without it");
    error |= reserve_fragment_uniforms();
    draw_step("stencil test, again with fragment uniforms");
    error |= reserve_vertex_uniforms();
    draw_step("stencil test, again with both");
    end_steps("stencil test");

    begin_steps("switched off");
    reserve_both();
    sceGxmSetFrontFragmentProgramEnable(render_context, SCE_GXM_FRAGMENT_PROGRAM_DISABLED);
    draw_step("switched off");
    set_programs();
    sceGxmSetFrontFragmentProgramEnable(render_context, SCE_GXM_FRAGMENT_PROGRAM_ENABLED);
    draw_step("switched off, again and on");
    error |= reserve_fragment_uniforms();
    draw_step("switched off, again with fragment uniforms");
    end_steps("switched off");

    begin_steps("fragment state");
    reserve_both();
    sceGxmSetPrecomputedFragmentState(render_context, &fragment_state);
    draw_step("fragment state");
    set_programs();
    sceGxmSetPrecomputedFragmentState(render_context, NULL);
    draw_step("fragment state, again without it");
    error |= reserve_fragment_uniforms();
    draw_step("fragment state, again with fragment uniforms");
    end_steps("fragment state");

    begin_steps("vertex state");
    reserve_both();
    sceGxmSetPrecomputedVertexState(render_context, &vertex_state);
    draw_step("vertex state");
    set_programs();
    sceGxmSetPrecomputedVertexState(render_context, NULL);
    draw_step("vertex state, again without it");
    error |= reserve_vertex_uniforms();
    draw_step("vertex state, again with vertex uniforms");
    end_steps("vertex state");
    PRINT("reserve and set the uniforms", error);
    test_exit();
    return 0;
}
