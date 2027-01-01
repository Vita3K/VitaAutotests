// What the lists of a new deferred context draw before they set a viewport: nothing. Its viewport is empty, although
// the scene that executes the list has one for the whole surface. It has no region clip, so a list can draw to the
// whole surface once it sets a viewport.
//
// Each case has a new deferred context, in the memory of the one before, and a surface of four tiles, which starts
// black. The scene executes one list, which
// - draws a red square over the top left tile
// - makes the change that the line names
// - draws a green square over the bottom right tile, which a region clip at the top left would hide
// - enables the viewport again, sets it for the whole surface, and sets no region clip
// - draws a blue square over the top right tile, so each case shows that the list was executed
// A line has the error of the execution and the colors of the top left, top right, bottom left and bottom right tile,
// "-" for a black one.
//
// A viewport with a scale of 0 in one direction is empty too, because every triangle becomes a line. An empty viewport
// doesn't matter while it's disabled, because the vertex program returns pixels then.
#define LIST_RING (64 * 1024u)
#define LIST_PLACES 1
#include "command_lists.h"

#define TILE 32

enum { TOP_LEFT, TOP_RIGHT, BOTTOM_LEFT, BOTTOM_RIGHT, TILES };
enum { NOTHING, REGION_CLIP, VIEWPORT, DEFAULT_VIEWPORT, NO_WIDTH, NO_HEIGHT, DISABLED, CHANGES };

static const char *const names[CHANGES] = {
    "nothing",
    "region clip",
    "viewport",
    "default region clip and viewport",
    "viewport without a width",
    "viewport without a height",
    "disabled viewport",
};

// Prints a step only when it fails, because everything after it needs it. The test ends then
static void need(int change, const char *step, int error) {
    if (error == 0)
        return;
    PRINTF(error, "%s: %s", names[change], step);
    test_exit();
}

static void change_state(SceGxmContext *context, int change) {
    const float half = LIST_SURFACE / 2.0f;
    switch (change) {
    case REGION_CLIP:
        sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, LIST_SURFACE - 1, LIST_SURFACE - 1);
        break;
    case VIEWPORT: sceGxmSetViewport(context, half, half, half, -half, 0, 1); break;
    case DEFAULT_VIEWPORT:
        sceGxmSetDefaultRegionClipAndViewport(context, LIST_SURFACE - 1, LIST_SURFACE - 1);
        break;
    case NO_WIDTH: sceGxmSetViewport(context, half, 0, half, -half, 0, 1); break;
    case NO_HEIGHT: sceGxmSetViewport(context, half, half, half, 0, 0, 1); break;
    case DISABLED: sceGxmSetViewportEnable(context, SCE_GXM_VIEWPORT_DISABLED); break;
    default: break;
    }
}

// Draws a tile with a matrix that leaves the positions as they are, in pixels
static int draw_pixels(SceGxmContext *context, int tile, int color) {
    static const float matrix[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    int error = reserve_list_uniforms(context, color);
    void *uniforms = NULL;
    if (error == 0)
        error = sceGxmReserveVertexDefaultUniformBuffer(context, &uniforms);
    if (error == 0)
        error = is_in_list_ring(context, LIST_VERTEX, uniforms, sizeof(matrix))
                    ? sceGxmSetUniformDataF(uniforms, lists.matrix, 0, 16, matrix)
                    : -1;
    return error != 0 ? error : draw_list_vertices(context, tile);
}

static int record_change(SceGxmContext *context, int change, SceGxmCommandList *list) {
    int error = sceGxmBeginCommandList(context);
    if (error != 0)
        return error;
    // A new deferred context tests and writes depth, and the scene has no surface for it
    sceGxmSetFrontDepthFunc(context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetVertexProgram(context, lists.vertex_program);
    sceGxmSetFragmentProgram(context, lists.fragment_program);
    error = draw_list_cell(context, TOP_LEFT, LIST_RED);
    change_state(context, change);
    if (error == 0)
        error = change == DISABLED ? draw_pixels(context, BOTTOM_RIGHT, LIST_GREEN)
                                   : draw_list_cell(context, BOTTOM_RIGHT, LIST_GREEN);
    sceGxmSetViewportEnable(context, SCE_GXM_VIEWPORT_ENABLED);
    set_list_state(context);
    if (error == 0)
        error = draw_list_cell(context, TOP_RIGHT, LIST_BLUE);
    const int ended = render_end_list(context, list);
    return error != 0 ? error : ended;
}

static const char *get_tile_color(int tile) {
    const volatile unsigned int *const first = &lists.pixels[(tile / 2 * LIST_SURFACE + tile % 2) * TILE];
    for (int y = 0; y < TILE; y++)
        for (int x = 0; x < TILE; x++)
            if (first[y * LIST_SURFACE + x] != first[0])
                return "not one color";
    return list_color_name(first[0]);
}

static void print_tiles(int change, int error) {
    char line[160];
    const int length = sceClibSnprintf(line, sizeof(line), "%s: 0x%08X, %s %s %s %s\n", names[change], error,
                                       get_tile_color(TOP_LEFT), get_tile_color(TOP_RIGHT),
                                       get_tile_color(BOTTOM_LEFT), get_tile_color(BOTTOM_RIGHT));
    test_output(line, length);
}

int main(void) {
    static char host_memory[SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE] __attribute__((aligned(16)));
    set_up_lists();
    // The helpers draw four cells, which are the tiles here
    for (int i = 0; i < TILES * 4; i++) {
        const render_texture_vertex vertex
            = { (i / 4 % 2 + (i & 1)) * TILE, (i / 8 + (i >> 1 & 1)) * TILE, 0.5f, 0, 0 };
        lists.vertices[i] = vertex;
    }
    for (int change = 0; change < CHANGES; change++) {
        SceGxmContext *context;
        SceGxmCommandList list;
        need(change, "create the deferred context", create_list_context(host_memory, &context));
        need(change, "set its memory", set_list_memory(context, 0));
        need(change, "record the list", record_change(context, change, &list));
        need(change, "begin the scene", begin_list_scene(NULL, NULL));
        const int error = sceGxmExecuteCommandList(render_context, &list);
        end_list_scene(names[change]);
        print_tiles(change, error);
        need(change, "destroy the deferred context", sceGxmDestroyDeferredContext(context));
    }
    test_exit();
    return 0;
}
