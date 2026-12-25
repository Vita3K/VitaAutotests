// Checks what is stored when a scene loads depth from one surface, stores to another one, and only draws to a part of
// it.
// separate_surfaces.h has the setup. A scene stores depth 0.25 to all of the DF32 surface A. The next one loads A and
// stores to the DF32 surface B, and draws depth 0.75 over the left half. Then B is checked for 0.75 in the left half
// and 0.25 in the right one, and A for 0.25 in both. "multisampled copy" does it with 2x multisampling.
#include "separate_surfaces.h"

static void copy(int multisampled, volatile unsigned char *memory) {
    SceGxmDepthStencilSurface a, b;
    int error = init_depth(&a, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, memory + DEPTH_A * BLOCK_BYTES, NULL);
    if (error == 0)
        error = init_depth(&b, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, memory + DEPTH_B * BLOCK_BYTES, NULL);
    if (error == 0)
        error = store_depth(multisampled, memory, &a);
    if (error == 0) {
        sceGxmDepthStencilSurfaceSetForceLoadMode(&a, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
        sceGxmDepthStencilSurfaceSetForceStoreMode(&b, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
        error = begin_scene(multisampled, memory, &a, &b);
    }
    if (error == 0) {
        draw(multisampled, SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_WRITE_ENABLED, 0, 0.75f, BLACK);
        error = render_end_surface();
    }
    PRINTF(error, "%s: scenes", multisampled ? "multisampled copy" : "copy");
    if (error < 0)
        return;
    check_depth(multisampled ? "multisampled copy, B" : "copy, B", multisampled, memory, &b, 0.75f, 0.25f);
    check_depth(multisampled ? "multisampled copy, A" : "copy, A", multisampled, memory, &a, 0.25f, 0.25f);
}

int main(void) {
    volatile unsigned char *memory = set_up(2);
    copy(0, memory);
    copy(1, memory + BLOCKS * BLOCK_BYTES);
    test_exit();
    return 0;
}
