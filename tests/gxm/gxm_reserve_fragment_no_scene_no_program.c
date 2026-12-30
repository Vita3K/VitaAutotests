// sceGxmReserveFragmentDefaultUniformBuffer outside of a scene, for an immediate context that has a vertex program but
// no fragment program. The error is the one for the missing scene and not the one for the missing program, so the scene
// is checked first. gxm_reserve_fragment_no_scene has the same with both programs, and render_draw_without_program has
// a scene without the fragment program.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    sceGxmSetVertexProgram(render_context, small_vertex);
    void *buffer = own_memory;
    PRINT("reserve fragment uniforms without a scene and a fragment program",
          sceGxmReserveFragmentDefaultUniformBuffer(render_context, &buffer));
    PRINT("the output stays as it was", buffer == own_memory);

    test_exit();
    return 0;
}
