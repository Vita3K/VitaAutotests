// sceGxmReserveVertexDefaultUniformBuffer outside of a scene, for an immediate context with both programs. It's
// refused, and the output stays as it was. gxm_reserve_vertex_no_scene_no_program has the same without a vertex
// program, and gxm_deferred_reserve_vertex_no_list a deferred context outside of a list.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    sceGxmSetVertexProgram(render_context, small_vertex);
    sceGxmSetFragmentProgram(render_context, fragment);
    void *buffer = own_memory;
    PRINT("reserve vertex uniforms outside of a scene",
          sceGxmReserveVertexDefaultUniformBuffer(render_context, &buffer));
    PRINT("the output stays as it was", buffer == own_memory);

    test_exit();
    return 0;
}
