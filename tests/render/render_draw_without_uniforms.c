// How long the default uniform buffers that a draw needs stay reserved.
//
// A draw fails and draws nothing when one of its programs has default uniforms and no buffer for them.
// - programs: a reserved buffer serves all draws until another program is set. The same program again
//   changes nothing, unless no draw has used the buffer yet.
// - flush: sceGxmMidSceneFlush drops the vertex buffer, unless it is told to preserve it.
// - disabled: a fragment program that is switched off needs no buffer, also when its blend info does that.
// - next scene: the end of a scene drops both buffers.
// - states: a precomputed state has a buffer of its own, which goes away with the state.
// - own memory: a buffer that the app sets itself stays for other programs and for the next scene.
// The buffers of the context are yellow, the ones of states and of the app are green.
#include "draw_steps.h"

static SceGxmVertexProgram *other_vertex_program;
static SceGxmFragmentProgram *other_fragment_program;
// Has uniforms too, but writes no channel
static SceGxmFragmentProgram *no_channel_program;

// Programs that do the same as the ones of the steps, but are made from copies of their shaders
static void make_other_programs(void) {
    static const char *const names[2] = { "aPosition", "aTexcoord" };
    SceGxmVertexAttribute attributes[2];
    for (int i = 0; i < 2; i++) {
        const SceGxmProgramParameter *const parameter = sceGxmProgramFindParameterByName(texture_v_gxp, names[i]);
        if (parameter == NULL) {
            PRINT("find the attributes", -1);
            test_exit();
        }
        attributes[i] = (SceGxmVertexAttribute){ .streamIndex = 0,
                                                 .offset = i * 3 * sizeof(float),
                                                 .format = SCE_GXM_ATTRIBUTE_FORMAT_F32,
                                                 .componentCount = 3 - i,
                                                 .regIndex = sceGxmProgramParameterGetResourceIndex(parameter) };
    }
    const SceGxmVertexStream stream = { sizeof(render_texture_vertex), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    static const SceGxmBlendInfo no_channel = { SCE_GXM_COLOR_MASK_NONE,   SCE_GXM_BLEND_FUNC_NONE,
                                                SCE_GXM_BLEND_FUNC_NONE,   SCE_GXM_BLEND_FACTOR_ONE,
                                                SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE,
                                                SCE_GXM_BLEND_FACTOR_ZERO };
    const unsigned int vertex_size = sceGxmProgramGetSize(texture_v_gxp);
    const unsigned int fragment_size = sceGxmProgramGetSize(clear_f_gxp);
    int vertex_error = -1, fragment_error = -1, no_channel_error = -1;
    unsigned char *const vertex = malloc(vertex_size);
    void *const fragments[2] = { malloc(fragment_size), malloc(fragment_size) };
    if (vertex != NULL && fragments[0] != NULL && fragments[1] != NULL) {
        sceClibMemcpy(vertex, texture_v_gxp, vertex_size);
        for (int i = 0; i < 2; i++)
            sceClibMemcpy(fragments[i], clear_f_gxp, fragment_size);
        other_vertex_program
            = render_vertex_program_from((const SceGxmProgram *)vertex, attributes, 2, &stream, 1, &vertex_error);
        other_fragment_program
            = render_texture_program_from(fragments[0], SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &fragment_error);
        no_channel_program = render_color_program_blend_from(
            fragments[1], &no_channel, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &no_channel_error);
    }
    PRINT("make the other vertex program", vertex_error);
    PRINT("make the other fragment program", fragment_error);
    PRINT("make the program that writes no channel", no_channel_error);
    if (other_vertex_program == NULL || other_fragment_program == NULL || no_channel_program == NULL)
        test_exit();
}

static void set_programs(void) {
    sceGxmSetVertexProgram(render_context, step_vertex_program);
    sceGxmSetFragmentProgram(render_context, step_fragment_program);
}

int main(void) {
    set_up_steps();
    make_other_programs();

    int error = 0;
    begin_steps("programs");
    set_programs();
    draw_step("nothing reserved");
    error |= reserve_vertex_uniforms();
    draw_step("only vertex uniforms");
    error |= reserve_fragment_uniforms();
    draw_step("both");
    set_programs();
    draw_step("the same programs again");
    error |= reserve_vertex_uniforms();
    sceGxmSetVertexProgram(render_context, step_vertex_program);
    draw_step("vertex uniforms reserved, the same program again");
    error |= reserve_vertex_uniforms();
    draw_step("vertex uniforms reserved after that");
    error |= reserve_fragment_uniforms();
    sceGxmSetFragmentProgram(render_context, step_fragment_program);
    draw_step("fragment uniforms reserved, the same program again");
    error |= reserve_fragment_uniforms();
    draw_step("fragment uniforms reserved after that");
    sceGxmSetVertexProgram(render_context, other_vertex_program);
    draw_step("another vertex program");
    error |= reserve_vertex_uniforms();
    draw_step("another vertex program, reserved");
    sceGxmSetFragmentProgram(render_context, other_fragment_program);
    draw_step("another fragment program");
    error |= reserve_fragment_uniforms();
    draw_step("another fragment program, reserved");
    end_steps("programs");
    PRINT("reserve and set the uniforms", error);

    int preserve, flush;
    error = 0;
    begin_steps("flush");
    set_programs();
    error |= reserve_vertex_uniforms();
    error |= reserve_fragment_uniforms();
    draw_step("before a flush");
    preserve = sceGxmMidSceneFlush(render_context, SCE_GXM_MIDSCENE_PRESERVE_DEFAULT_UNIFORM_BUFFERS, NULL, NULL);
    draw_step("after a flush that preserves");
    flush = sceGxmMidSceneFlush(render_context, 0, NULL, NULL);
    draw_step("after a flush");
    error |= reserve_vertex_uniforms();
    draw_step("after a flush, vertex uniforms reserved");
    end_steps("flush");
    PRINT("flush and preserve", preserve);
    PRINT("flush", flush);
    PRINT("reserve and set the uniforms", error);

    error = 0;
    begin_steps("disabled");
    set_programs();
    error |= reserve_vertex_uniforms();
    sceGxmSetFrontFragmentProgramEnable(render_context, SCE_GXM_FRAGMENT_PROGRAM_DISABLED);
    draw_step("fragment program disabled");
    sceGxmSetFrontFragmentProgramEnable(render_context, SCE_GXM_FRAGMENT_PROGRAM_ENABLED);
    draw_step("fragment program enabled");
    error |= reserve_fragment_uniforms();
    draw_step("fragment program enabled, reserved");
    sceGxmSetFragmentProgram(render_context, no_channel_program);
    draw_step("fragment program that writes no channel");
    sceGxmSetFragmentProgram(render_context, step_fragment_program);
    draw_step("fragment program from before, nothing reserved");
    end_steps("disabled");
    PRINT("reserve and set the uniforms", error);

    error = 0;
    begin_steps("next scene");
    draw_step("next scene, nothing reserved");
    error |= reserve_fragment_uniforms();
    draw_step("next scene, only fragment uniforms");
    error |= reserve_vertex_uniforms();
    draw_step("next scene, both");
    end_steps("next scene");
    PRINT("reserve and set the uniforms", error);

    static SceGxmPrecomputedVertexState vertex_state;
    static SceGxmPrecomputedFragmentState fragment_state;
    PRINT("make the states", make_step_states(&vertex_state, &fragment_state));
    error = 0;
    begin_steps("states");
    set_programs();
    sceGxmSetPrecomputedVertexState(render_context, &vertex_state);
    sceGxmSetPrecomputedFragmentState(render_context, &fragment_state);
    draw_step("both states");
    sceGxmSetPrecomputedFragmentState(render_context, NULL);
    draw_step("only the vertex state");
    error |= reserve_fragment_uniforms();
    draw_step("only the vertex state, fragment uniforms reserved");
    sceGxmSetPrecomputedVertexState(render_context, NULL);
    draw_step("no state, only fragment uniforms reserved");
    end_steps("states");
    PRINT("reserve and set the uniforms", error);

    void *const matrix = step_memory(sceGxmProgramGetDefaultUniformBufferSize(texture_v_gxp));
    void *const color = step_memory(sceGxmProgramGetDefaultUniformBufferSize(clear_f_gxp));
    PRINT("set the matrix in own memory", set_step_matrix(matrix));
    PRINT("set the color in own memory", set_step_color(color, step_green));
    int set_vertex, set_fragment;
    begin_steps("own memory");
    set_programs();
    set_vertex = sceGxmSetVertexDefaultUniformBuffer(render_context, matrix);
    set_fragment = sceGxmSetFragmentDefaultUniformBuffer(render_context, color);
    draw_step("own memory");
    sceGxmSetVertexProgram(render_context, other_vertex_program);
    sceGxmSetFragmentProgram(render_context, other_fragment_program);
    draw_step("own memory, other programs");
    end_steps("own memory");
    PRINT("set vertex uniforms in own memory", set_vertex);
    PRINT("set fragment uniforms in own memory", set_fragment);
    begin_steps("own memory, next scene");
    draw_step("own memory, next scene");
    end_steps("own memory, next scene");
    test_exit();
    return 0;
}
