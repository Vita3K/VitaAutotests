// Which draws use a state of a context after it was set: the ones after sceGxmMidSceneFlush(), after a command list
// with another setting, in the next list of a deferred context, and in the next scene. context_state.h describes a line
// of the output. This test has the states that apply to both sides of a triangle, and the ones of the stencil test,
// which each side has for itself. render_context_state_sides has the other ones with a front and a back, and
// render_context_state_one_sided the ones of the back without two sided drawing.
#include <psp2/gxm.h>

#include "context_state.h"
#include "render.h"
#include "test.h"

#define LAST_PIXEL (STATE_SURFACE - 1)

static SceGxmPrecomputedVertexState vertex_state;
static SceGxmPrecomputedFragmentState fragment_state;

static void color_program(SceGxmContext *context) {
    sceGxmSetFragmentProgram(context, state.fragment_programs[1]);
}

// Only the back side has nothing to draw with it
static void no_back_side(SceGxmContext *context) {
    state_set_stencil(context, BACK, SCE_GXM_STENCIL_FUNC_NEVER, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
}

static void cull_mode(SceGxmContext *context, int side, int second) {
    (void)side;
    sceGxmSetCullMode(context, second ? SCE_GXM_CULL_CW : SCE_GXM_CULL_NONE);
}

static void two_sided(SceGxmContext *context, int side, int second) {
    (void)side;
    sceGxmSetTwoSidedEnable(context, second ? SCE_GXM_TWO_SIDED_ENABLED : SCE_GXM_TWO_SIDED_DISABLED);
}

// The first setting of the viewport and of the region clip is the one that a new scene has
static void viewport_position(SceGxmContext *context, int side, int second) {
    const float half = STATE_SURFACE / 2.0f;
    (void)side;
    sceGxmSetViewport(context, half + second * 2, half, half + second, -half, 0.5f, 0.5f);
}

static void viewport_depth(SceGxmContext *context, int side, int second) {
    const float half = STATE_SURFACE / 2.0f;
    (void)side;
    sceGxmSetViewport(context, half, half, half, -half, second ? 0.25f : 0.5f, 0.5f);
}

// Without a viewport the positions are pixels, which puts everything to the left of the surface
static void viewport_enable(SceGxmContext *context, int side, int second) {
    (void)side;
    sceGxmSetViewportEnable(context, second ? SCE_GXM_VIEWPORT_DISABLED : SCE_GXM_VIEWPORT_ENABLED);
}

static void region_clip(SceGxmContext *context, int side, int second) {
    (void)side;
    sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_OUTSIDE, second ? STATE_TILE : 0, 0, LAST_PIXEL, LAST_PIXEL);
}

static void region_clip_mode(SceGxmContext *context, int side, int second) {
    (void)side;
    sceGxmSetRegionClip(context, second ? SCE_GXM_REGION_CLIP_OUTSIDE : SCE_GXM_REGION_CLIP_NONE, STATE_TILE, 0,
                        LAST_PIXEL, LAST_PIXEL);
}

static void vertex_program(SceGxmContext *context, int side, int second) {
    (void)side;
    sceGxmSetVertexProgram(context, state.vertex_programs[second]);
}

static void fragment_program(SceGxmContext *context, int side, int second) {
    (void)side;
    sceGxmSetFragmentProgram(context, state.fragment_programs[second]);
}

static void texture(SceGxmContext *context, int side, int second) {
    (void)side;
    state_note(sceGxmSetFragmentTexture(context, 0, &state.textures[second]));
}

static void first_stream(SceGxmContext *context, int side, int second) {
    (void)side;
    state_note(sceGxmSetVertexStream(context, 0, state.positions[second]));
}

static void second_stream(SceGxmContext *context, int side, int second) {
    (void)side;
    state_note(sceGxmSetVertexStream(context, 1, state.texcoords[second]));
}

static void vertex_uniforms(SceGxmContext *context, int side, int second) {
    (void)side;
    state_note(sceGxmSetVertexDefaultUniformBuffer(context, state.matrices[second]));
}

static void fragment_uniforms(SceGxmContext *context, int side, int second) {
    (void)side;
    state_note(sceGxmSetFragmentDefaultUniformBuffer(context, state.colors[second]));
}

static void precomputed_vertex_state(SceGxmContext *context, int side, int second) {
    (void)side;
    sceGxmSetPrecomputedVertexState(context, second ? &vertex_state : NULL);
}

static void precomputed_fragment_state(SceGxmContext *context, int side, int second) {
    (void)side;
    sceGxmSetPrecomputedFragmentState(context, second ? &fragment_state : NULL);
}

#define ONE_SIDE FRONT, SCE_GXM_TWO_SIDED_DISABLED
#define FRONT_SIDE FRONT, SCE_GXM_TWO_SIDED_ENABLED
#define BACK_SIDE BACK, SCE_GXM_TWO_SIDED_ENABLED

static const struct context_state states[] = {
    { "cull mode", cull_mode, ONE_SIDE, NULL },
    { "two sided", two_sided, ONE_SIDE, no_back_side },
    { "depth function", state_depth_function, ONE_SIDE, NULL },
    { "depth write", state_depth_write, ONE_SIDE, NULL },
    { "depth bias", state_depth_bias, ONE_SIDE, NULL },
    { "polygon mode", state_polygon_mode, ONE_SIDE, NULL },
    { "line width", state_line_width, ONE_SIDE, state_lines },
    { "fragment program enable", state_fragment_program_enable, ONE_SIDE, NULL },
    { "front stencil function", state_stencil_function, FRONT_SIDE, NULL },
    { "back stencil function", state_stencil_function, BACK_SIDE, NULL },
    { "front stencil operation", state_stencil_operation, FRONT_SIDE, NULL },
    { "back stencil operation", state_stencil_operation, BACK_SIDE, NULL },
    { "front stencil ref", state_stencil_ref, FRONT_SIDE, state_replace_stencil },
    { "back stencil ref", state_stencil_ref, BACK_SIDE, state_replace_stencil },
    { "front stencil compare mask", state_stencil_compare_mask, FRONT_SIDE, state_compare_with_one },
    { "back stencil compare mask", state_stencil_compare_mask, BACK_SIDE, state_compare_with_one },
    { "front stencil write mask", state_stencil_write_mask, FRONT_SIDE, state_replace_stencil },
    { "back stencil write mask", state_stencil_write_mask, BACK_SIDE, state_replace_stencil },
    { "viewport position", viewport_position, ONE_SIDE, NULL },
    { "viewport depth", viewport_depth, ONE_SIDE, NULL },
    { "viewport enable", viewport_enable, ONE_SIDE, NULL },
    { "region clip", region_clip, ONE_SIDE, NULL },
    { "region clip mode", region_clip_mode, ONE_SIDE, NULL },
    { "vertex program", vertex_program, ONE_SIDE, NULL },
    { "fragment program", fragment_program, ONE_SIDE, NULL },
    { "texture", texture, ONE_SIDE, NULL },
    { "vertex stream 0", first_stream, ONE_SIDE, NULL },
    { "vertex stream 1", second_stream, ONE_SIDE, NULL },
    { "vertex uniforms", vertex_uniforms, ONE_SIDE, NULL },
    { "fragment uniforms", fragment_uniforms, ONE_SIDE, color_program },
    { "precomputed vertex state", precomputed_vertex_state, ONE_SIDE, NULL },
    { "precomputed fragment state", precomputed_fragment_state, ONE_SIDE, NULL },
};

int main(void) {
    set_up_states();
    // The states have the second matrix and the second texture
    state_step("make the precomputed vertex state",
               sceGxmPrecomputedVertexStateInit(
                   &vertex_state, state.vertex_programs[0],
                   state_memory(sceGxmGetPrecomputedVertexStateSize(state.vertex_programs[0]))));
    sceGxmPrecomputedVertexStateSetDefaultUniformBuffer(&vertex_state, state.matrices[1]);
    state_step("make the precomputed fragment state",
               sceGxmPrecomputedFragmentStateInit(
                   &fragment_state, state.fragment_programs[0],
                   state_memory(sceGxmGetPrecomputedFragmentStateSize(state.fragment_programs[0]))));
    state_step("set its texture", sceGxmPrecomputedFragmentStateSetTexture(&fragment_state, 0, &state.textures[1]));
    run_states(states, sizeof(states) / sizeof(*states));
    test_exit();
    return 0;
}
