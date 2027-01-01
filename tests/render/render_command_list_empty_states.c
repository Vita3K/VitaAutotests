// What a draw returns while a precomputed state is set that never got a default uniform buffer.
//
// A draw fails with 0x805B0011 when one of its programs has default uniforms and no buffer for them. A program whose
// precomputed state is set takes them from the state, and nothing checks whether the state has a buffer, so these draws
// are accepted. They are recorded into a list that no scene executes, because the GPU would read the uniforms from
// memory that isn't there.
#include "command_lists.h"

static SceGxmContext *recorder;
static SceGxmPrecomputedDraw precomputed_draw;

static void make_precomputed_draw(void) {
    const void *const vertices = lists.vertices;
    void *const memory = render_texture_memory(sceGxmGetPrecomputedDrawSize(lists.vertex_program));
    list_step("allocate the memory of the precomputed draw", memory == NULL ? -1 : 0);
    list_step("make the precomputed draw", sceGxmPrecomputedDrawInit(&precomputed_draw, lists.vertex_program, memory));
    list_step("set its vertices", sceGxmPrecomputedDrawSetAllVertexStreams(&precomputed_draw, &vertices));
    sceGxmPrecomputedDrawSetParams(&precomputed_draw, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16,
                                   lists.indices, 4);
}

static int reserve(int (*reserve_buffer)(SceGxmContext *, void **)) {
    void *uniforms = NULL;
    const int error = reserve_buffer(recorder, &uniforms);
    return error == 0 && uniforms == NULL ? -1 : error;
}

// Tries a draw with each of the three functions
static void try_draws(const char *name) {
    PRINTF(sceGxmDraw(recorder, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, lists.indices, 4),
           "%s, sceGxmDraw", name);
    PRINTF(sceGxmDrawInstanced(recorder, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, lists.indices, 4,
                               4),
           "%s, sceGxmDrawInstanced", name);
    PRINTF(sceGxmDrawPrecomputed(recorder, &precomputed_draw), "%s, sceGxmDrawPrecomputed", name);
}

int main(void) {
    static char host_memory[SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE] __attribute__((aligned(16)));
    static SceGxmPrecomputedVertexState vertex_state;
    static SceGxmPrecomputedFragmentState fragment_state;
    set_up_lists();
    list_step("create a deferred context", create_list_context(host_memory, &recorder));
    list_step("set its memory", set_list_memory(recorder, 0));
    void *const vertex_memory = render_texture_memory(sceGxmGetPrecomputedVertexStateSize(lists.vertex_program));
    void *const fragment_memory = render_texture_memory(sceGxmGetPrecomputedFragmentStateSize(lists.fragment_program));
    list_step("allocate the memory of the states", vertex_memory == NULL || fragment_memory == NULL ? -1 : 0);
    list_step("make a vertex state",
              sceGxmPrecomputedVertexStateInit(&vertex_state, lists.vertex_program, vertex_memory));
    list_step("make a fragment state",
              sceGxmPrecomputedFragmentStateInit(&fragment_state, lists.fragment_program, fragment_memory));
    make_precomputed_draw();
    PRINT("the vertex state has no default uniforms",
          sceGxmPrecomputedVertexStateGetDefaultUniformBuffer(&vertex_state) == NULL);
    PRINT("the fragment state has no default uniforms",
          sceGxmPrecomputedFragmentStateGetDefaultUniformBuffer(&fragment_state) == NULL);

    list_step("begin a list", sceGxmBeginCommandList(recorder));
    set_list_state(recorder);
    PRINT("set the vertices", sceGxmSetVertexStream(recorder, 0, lists.vertices));
    try_draws("nothing");
    sceGxmSetPrecomputedVertexState(recorder, &vertex_state);
    try_draws("vertex state");
    sceGxmSetPrecomputedFragmentState(recorder, &fragment_state);
    try_draws("both states");
    sceGxmSetPrecomputedVertexState(recorder, NULL);
    try_draws("fragment state");
    PRINT("reserve vertex uniforms", reserve(sceGxmReserveVertexDefaultUniformBuffer));
    try_draws("fragment state and vertex uniforms");
    sceGxmSetPrecomputedFragmentState(recorder, NULL);
    try_draws("vertex uniforms");
    PRINT("reserve fragment uniforms", reserve(sceGxmReserveFragmentDefaultUniformBuffer));
    try_draws("vertex and fragment uniforms");
    SceGxmCommandList list;
    PRINT("end the list", render_end_list(recorder, &list));
    test_exit();
    return 0;
}
