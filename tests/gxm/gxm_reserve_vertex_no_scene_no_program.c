// sceGxmReserveVertexDefaultUniformBuffer outside of a scene, for an immediate context that has a fragment program but
// no vertex program. The error is the one for the missing scene and not the one for the missing program, so the scene
// is checked first. gxm_reserve_vertex_no_scene has the same with both programs, and render_draw_without_program has a
// scene without the vertex program.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    sceGxmSetFragmentProgram(render_context, fragment);
    void *buffer = own_memory;
    PRINT("reserve vertex uniforms without a scene and a vertex program",
          sceGxmReserveVertexDefaultUniformBuffer(render_context, &buffer));
    PRINT("the output stays as it was", buffer == own_memory);

    test_exit();
    return 0;
}
