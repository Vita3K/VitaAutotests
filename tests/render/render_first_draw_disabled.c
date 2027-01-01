// The first draw of an app has a fragment program that writes no channel. Such a program is disabled, so the draw needs
// no buffer for its default uniforms, and the app has never reserved or set one.
//
// The draw is accepted and the surface keeps its color, so nothing may read these uniforms. The draws after it have a
// buffer, first with the same program and then with one that writes all channels, which shows that the scene goes on.
#include "draw_steps.h"

int main(void) {
    static const SceGxmBlendInfo no_channel = { SCE_GXM_COLOR_MASK_NONE,   SCE_GXM_BLEND_FUNC_NONE,
                                                SCE_GXM_BLEND_FUNC_NONE,   SCE_GXM_BLEND_FACTOR_ONE,
                                                SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE,
                                                SCE_GXM_BLEND_FACTOR_ZERO };
    set_up_steps();
    // The helpers have registered clear_f themselves already
    const unsigned int size = sceGxmProgramGetSize(clear_f_gxp);
    SceGxmProgram *const shader = malloc(size);
    PRINT_NEEDED(shader == NULL ? -1 : 0, "copy the shader");
    sceClibMemcpy(shader, clear_f_gxp, size);
    int error = 0;
    SceGxmFragmentProgram *const disabled
        = render_color_program_blend_from(shader, &no_channel, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    PRINT_NEEDED(error, "make the program that writes no channel");

    begin_steps("scene");
    sceGxmSetVertexProgram(render_context, step_vertex_program);
    sceGxmSetFragmentProgram(render_context, disabled);
    error = reserve_vertex_uniforms();
    draw_step("writes no channel, no uniforms");
    error |= reserve_fragment_uniforms();
    draw_step("writes no channel, with uniforms");
    sceGxmSetFragmentProgram(render_context, step_fragment_program);
    error |= reserve_fragment_uniforms();
    draw_step("writes all channels, with uniforms");
    end_steps("scene");
    PRINT("reserve and set the uniforms", error);
    test_exit();
    return 0;
}
