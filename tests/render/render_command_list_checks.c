// Which command lists sceGxmExecuteCommandList refuses. Such a list draws nothing, and the scene goes on.
//
// Every list has a scene of its own. It draws the first cell in red, then the scene executes a list that draws the
// second cell in green and that nothing refuses.
// - Depth functions and stencil functions other than NEVER and ALWAYS, and mask updates, need a depth stencil surface
//   with this part, else the result is 0x805B001F. A line has the results without a surface and with the formats DF32,
//   S8, DF32_S8, DF32M, DF32M_S8, S8D24 and D16. The colors of the cells follow a result when they aren't what it
//   means.
// - The region clip of the draws can't end in a row of tiles below the last one of the scene's valid region, else the
//   result is 0x805B002B. A line has the result and the colors of the cells. The last list fails both checks.
// - Then the call outside of a scene, with a list that nothing was recorded into, with a deferred context, and with
//   NULL.
#include "command_lists.h"

static const SceGxmDepthStencilFormat formats[] = {
    0,
    SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
    SCE_GXM_DEPTH_STENCIL_FORMAT_S8,
    SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8,
    SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M,
    SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M_S8,
    SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
    SCE_GXM_DEPTH_STENCIL_FORMAT_D16,
};
#define FORMATS (sizeof(formats) / sizeof(formats[0]))

enum use {
    NOTHING,
    ONLY_WRITES,
    DEPTH,
    BACK_DEPTH,
    BACK_DEPTH_ONE_SIDED,
    STENCIL,
    BACK_STENCIL,
    BACK_STENCIL_ONE_SIDED,
    MASK_UPDATE,
    FIRST_DRAW,
    WITHOUT_DRAW,
    USES
};

static const char *const use_names[USES] = {
    "no tests",
    "only writes",
    "depth test",
    "depth test of the back",
    "depth test of the back, one sided",
    "stencil test",
    "stencil test of the back",
    "stencil test of the back, one sided",
    "mask update",
    "depth and stencil test of the first draw",
    "depth and stencil test without a draw",
};

static char host_memory[SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE] __attribute__((aligned(16)));
static SceGxmContext *context;
static SceGxmFragmentProgram *mask_program;
static SceGxmCommandList green;

static void set_tests(SceGxmDepthFunc depth, SceGxmStencilFunc stencil, SceGxmStencilOp op) {
    sceGxmSetFrontDepthFunc(context, depth);
    sceGxmSetFrontStencilFunc(context, stencil, op, op, op, 0xFF, 0xFF);
}

static void set_back_tests(SceGxmDepthFunc depth, SceGxmStencilFunc stencil) {
    sceGxmSetBackDepthFunc(context, depth);
    sceGxmSetBackStencilFunc(context, stencil, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                             SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
}

static void set_no_tests(void) {
    set_tests(SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP);
    set_back_tests(SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_STENCIL_FUNC_ALWAYS);
    sceGxmSetTwoSidedEnable(context, SCE_GXM_TWO_SIDED_DISABLED);
}

// Starts a list at the start of the memory, over the last one
static int begin_list(void) {
    int error = set_list_memory(context, 0);
    if (error == 0)
        error = sceGxmBeginCommandList(context);
    if (error == 0) {
        set_list_state(context);
        set_no_tests();
    }
    return error;
}

// Returns the first error
static int end_list(int error, SceGxmCommandList *list) {
    const int ended = render_end_list(context, list);
    return error != 0 ? error : ended;
}

// The tests pass for every sample, the surfaces start with a depth of 1 and a stencil of 0
static int record_use(enum use use, SceGxmCommandList *list) {
    int error = begin_list();
    if (error != 0)
        return error;
    const SceGxmDepthFunc depth = SCE_GXM_DEPTH_FUNC_LESS_EQUAL, no_depth = SCE_GXM_DEPTH_FUNC_ALWAYS;
    const SceGxmStencilFunc stencil = SCE_GXM_STENCIL_FUNC_EQUAL, no_stencil = SCE_GXM_STENCIL_FUNC_ALWAYS;
    switch (use) {
    case ONLY_WRITES:
        sceGxmSetFrontDepthWriteEnable(context, SCE_GXM_DEPTH_WRITE_ENABLED);
        set_tests(no_depth, no_stencil, SCE_GXM_STENCIL_OP_REPLACE);
        break;
    case DEPTH: set_tests(depth, no_stencil, SCE_GXM_STENCIL_OP_KEEP); break;
    case STENCIL: set_tests(no_depth, stencil, SCE_GXM_STENCIL_OP_KEEP); break;
    case BACK_DEPTH:
    case BACK_DEPTH_ONE_SIDED: set_back_tests(depth, no_stencil); break;
    case BACK_STENCIL:
    case BACK_STENCIL_ONE_SIDED: set_back_tests(no_depth, stencil); break;
    case FIRST_DRAW:
        set_tests(depth, stencil, SCE_GXM_STENCIL_OP_KEEP);
        error = draw_list_cell(context, 0, LIST_BLUE);
        set_no_tests();
        break;
    case WITHOUT_DRAW: set_tests(depth, stencil, SCE_GXM_STENCIL_OP_KEEP); break;
    default: break;
    }
    if (use == BACK_DEPTH || use == BACK_STENCIL)
        sceGxmSetTwoSidedEnable(context, SCE_GXM_TWO_SIDED_ENABLED);
    if (error == 0 && use != WITHOUT_DRAW)
        error = reserve_list_uniforms(context, LIST_RED);
    if (use == MASK_UPDATE)
        sceGxmSetFragmentProgram(context, mask_program);
    if (error == 0 && use != WITHOUT_DRAW)
        error = draw_list_vertices(context, 0);
    return end_list(error, list);
}

// Executes a list and then the green one in a scene, and returns what the first one returned, or the error of a scene
// that doesn't start. Nothing refuses the green one, so its error has a line of its own
static int execute(const char *name, SceGxmCommandList *list, const SceGxmValidRegion *region,
                   const SceGxmDepthStencilSurface *depth) {
    const int begun = begin_list_scene(region, depth);
    if (begun != 0)
        return begun;
    const int result = sceGxmExecuteCommandList(render_context, list);
    const int after = sceGxmExecuteCommandList(render_context, &green);
    if (after != 0)
        PRINTF(after, "%s: execute the green list", name);
    const int ended = sceGxmEndScene(render_context, NULL, NULL);
    // The scene may still be open and use the surface
    if (ended != 0) {
        PRINTF(result, "%s: execute the list", name);
        PRINTF(ended, "%s: end the scene", name);
        test_exit();
    }
    sceGxmFinish(render_context);
    return result;
}

// The same without a depth stencil surface, and prints the result and the cells. An error of the recording has a line
// of its own, because the execution can return the same one
static void print_execution(const char *name, int recorded, SceGxmCommandList *list, const SceGxmValidRegion *region) {
    if (recorded != 0)
        PRINTF(recorded, "%s: record the list", name);
    else
        print_list_cells(name, execute(name, list, region, NULL));
}

// Whether the list drew its cell, and the green one after it
static int has_drawn(int first) {
    const char *const colors[LIST_CELLS] = { first ? "red" : "-", "green", "-", "-" };
    for (int cell = 0; cell < LIST_CELLS; cell++)
        if (sceClibStrcmp(list_cell_color(cell), colors[cell]) != 0)
            return 0;
    return is_rest_empty();
}

static void test_uses(void *depth_memory, void *stencil_memory) {
    for (int use = 0; use < USES; use++) {
        SceGxmCommandList list;
        char line[640];
        int length = sceClibSnprintf(line, sizeof(line), "%s:", use_names[use]);
        for (unsigned int i = 0; i < FORMATS; i++) {
            SceGxmDepthStencilSurface depth;
            const int only_stencil = formats[i] == SCE_GXM_DEPTH_STENCIL_FORMAT_S8;
            const int has_stencil = only_stencil || formats[i] == SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8
                || formats[i] == SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M_S8;
            int error = 0;
            if (formats[i] != 0)
                error = sceGxmDepthStencilSurfaceInit(&depth, formats[i], SCE_GXM_DEPTH_STENCIL_SURFACE_TILED,
                                                      LIST_SURFACE, only_stencil ? NULL : depth_memory,
                                                      has_stencil ? stencil_memory : NULL);
            if (error == 0)
                error = record_use(use, &list);
            char name[80];
            sceClibSnprintf(name, sizeof(name), "%s, format 0x%08X", use_names[use], (unsigned int)formats[i]);
            // Not a result of the line, because the execution can return the same error, and no scene has drawn
            if (error != 0) {
                PRINTF(error, "%s: set up the surface and record the list", name);
                continue;
            }
            const int result = execute(name, &list, NULL, formats[i] != 0 ? &depth : NULL);
            length += sceClibSnprintf(line + length, sizeof(line) - length, " %X", (unsigned int)result);

            if (!has_drawn(result == 0 && use != MASK_UPDATE && use != WITHOUT_DRAW))
                length += sceClibSnprintf(line + length, sizeof(line) - length, " (%s %s %s %s)", list_cell_color(0),
                                          list_cell_color(1), list_cell_color(2), list_cell_color(3));
        }
        length += sceClibSnprintf(line + length, sizeof(line) - length, "\n");
        test_output(line, length);
    }
}

static const struct {
    const char *name;
    // The last row of pixels of the scene's valid region
    unsigned int region_end;
    SceGxmRegionClipMode mode;
    // The last column and row of the region clip
    unsigned int x_max, y_max;
} clips[] = {
    { "rows 0 to 63, clip to 31", 63, SCE_GXM_REGION_CLIP_OUTSIDE, 63, 31 },
    { "rows 0 to 63, clip to 63", 63, SCE_GXM_REGION_CLIP_OUTSIDE, 63, 63 },
    { "rows 0 to 63, clip to 64", 63, SCE_GXM_REGION_CLIP_OUTSIDE, 63, 64 },
    { "rows 0 to 63, clip to 63, 128 columns", 63, SCE_GXM_REGION_CLIP_OUTSIDE, 127, 63 },
    { "rows 0 to 63, clip to 64, mode NONE", 63, SCE_GXM_REGION_CLIP_NONE, 63, 64 },
    { "rows 0 to 31, clip to 31", 31, SCE_GXM_REGION_CLIP_OUTSIDE, 63, 31 },
    { "rows 0 to 31, clip to 32", 31, SCE_GXM_REGION_CLIP_OUTSIDE, 63, 32 },
    { "rows 0 to 32, clip to 63", 32, SCE_GXM_REGION_CLIP_OUTSIDE, 63, 63 },
    { "rows 0 to 32, clip to 64", 32, SCE_GXM_REGION_CLIP_OUTSIDE, 63, 64 },
};

static void test_clips(void) {
    SceGxmCommandList list;
    for (unsigned int i = 0; i < sizeof(clips) / sizeof(clips[0]); i++) {
        const SceGxmValidRegion region = { LIST_SURFACE - 1, clips[i].region_end };
        int result = begin_list();
        if (result == 0) {
            sceGxmSetRegionClip(context, clips[i].mode, 0, 0, clips[i].x_max, clips[i].y_max);
            result = end_list(draw_list_cell(context, 0, LIST_RED), &list);
        }
        print_execution(clips[i].name, result, &list, &region);
    }

    // The first of two draws, and a clip that no draw uses
    for (int with_draw = 1; with_draw >= 0; with_draw--) {
        int result = begin_list();
        if (result == 0) {
            sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, 63, 64);
            if (with_draw)
                result = draw_list_cell(context, 2, LIST_BLUE);
            sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, 63, 63);
            if (result == 0)
                result = draw_list_cell(context, 0, LIST_RED);
            sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, 63, 64);
            result = end_list(result, &list);
        }
        print_execution(with_draw ? "clip to 64 for the first draw" : "clip to 64 without a draw", result, &list, NULL);
    }

    int result = begin_list();
    if (result == 0) {
        sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, 63, 64);
        sceGxmSetFrontDepthFunc(context, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
        result = end_list(draw_list_cell(context, 0, LIST_RED), &list);
    }
    print_execution("clip to 64 and a depth test", result, &list, NULL);
}

static void test_arguments(void) {
    SceGxmCommandList list;
    static SceGxmCommandList nothing;
    list_step("record a list", record_use(NOTHING, &list));
    PRINT("outside of a scene", sceGxmExecuteCommandList(render_context, &list));
    PRINT("nothing recorded, outside of a scene", sceGxmExecuteCommandList(render_context, &nothing));
    print_execution("nothing recorded", 0, &nothing, NULL);
    PRINT("with a deferred context", sceGxmExecuteCommandList(context, &list));
    print_execution("the list", 0, &list, NULL);

    PRINT("NULL list, outside of a scene", sceGxmExecuteCommandList(render_context, NULL));
    print_execution("NULL list", 0, NULL, NULL);
    PRINT("NULL list, with a deferred context", sceGxmExecuteCommandList(context, NULL));
    PRINT("NULL context", sceGxmExecuteCommandList(NULL, &list));
}

int main(void) {
    set_up_lists();
    int error;
    void *const depth_memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                     LIST_SURFACE * LIST_SURFACE * 4, &error);
    list_step("allocate the depth", error);
    void *const stencil_memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, LIST_SURFACE * LIST_SURFACE, &error);
    list_step("allocate the stencil", error);
    mask_program = render_mask_update_program(&error);
    list_step("make the mask update program", error);
    list_step("create a deferred context", create_list_context(host_memory, &context));
    set_no_tests();
    list_step("memory for the green list", set_list_memory(context, 1));
    list_step("record the green list", record_list(context, 1, LIST_GREEN, &green));

    test_uses(depth_memory, stencil_memory);
    test_clips();
    test_arguments();
    test_exit();
    return 0;
}
