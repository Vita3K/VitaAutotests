// Checks which depth a scene starts with when it loads a surface that only has stencil and stores to one that also has
// depth. It is the background depth of the surface to load. separate_surfaces.h has the setup.
// A 2x multisampled scene stores depth 0.25 to all of the DF32_S8 surface B, and the CPU fills other memory with
// stencil 0x22. A scene without multisampling loads an S8 surface in that memory with a background depth of 0.5, and
// has B as the surface to store. It checks for a depth of 0.5 in the right half. In the left half it draws a green
// rectangle with depth 0.375, where that is less than the depth there and the stencil is 0x22.
// - "stored": that scene has force store on. Then B is checked for 0.375 in the left half and 0.5 in the right.
// - "not stored": it has force store off
#include "separate_surfaces.h"

#define STENCIL 0x22

static void load_stencil_only(int store, volatile unsigned char *memory) {
    const char *name = store ? "stored" : "not stored";
    SceGxmDepthStencilSurface b, stencil;
    int error = init_depth(&b, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8, memory + DEPTH_B * BLOCK_BYTES,
                           memory + STENCIL_B * BLOCK_BYTES);
    if (error == 0)
        error = init_depth(&stencil, SCE_GXM_DEPTH_STENCIL_FORMAT_S8, NULL, memory + LOADED_STENCIL * BLOCK_BYTES);
    if (error == 0)
        error = store_depth(1, memory, &b);
    for (int i = 0; i < SIZE * SIZE; i++)
        memory[LOADED_STENCIL * BLOCK_BYTES + i] = STENCIL;
    if (error == 0) {
        sceGxmDepthStencilSurfaceSetForceLoadMode(&stencil, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
        sceGxmDepthStencilSurfaceSetBackgroundDepth(&stencil, 0.5f);
        if (!store)
            sceGxmDepthStencilSurfaceSetForceStoreMode(&b, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
        error = begin_scene(0, memory, &stencil, &b);
    }
    if (error == 0) {
        draw_where_depth_is(0, 1, 0.5f);
        draw(0, SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_WRITE_DISABLED, 0, 0.375f, BLACK);
        sceGxmSetFrontStencilRef(render_context, STENCIL);
        sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP,
                                  SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
        draw(0, SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_DEPTH_WRITE_ENABLED, 0, 0.375f, GREEN);
        error = render_end_surface();
    }
    print_green(name, error, memory);
    if (error == 0 && store)
        check_depth("stored, B", 0, memory, &b, 0.375f, 0.5f);
}

int main(void) {
    volatile unsigned char *memory = set_up(2);
    load_stencil_only(1, memory);
    load_stencil_only(0, memory + BLOCKS * BLOCK_BYTES);
    test_exit();
    return 0;
}
