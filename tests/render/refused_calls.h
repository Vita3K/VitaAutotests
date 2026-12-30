// A command list that has calls between its two draws which have to be refused, and the same list in other colors
// without them. Each one has a new context and memory of its own, and is executed in a scene of its own, whose viewport
// is another one than that of the list. The colors show which of the two lists a scene executed. After the calls the
// list only gets new uniforms, so the second cell has the right color and place only when the calls left the viewport,
// the programs and the vertices as they were. Before the list the context has none of them, so going back to an older
// state shows too.
#pragma once

#include "command_lists.h"

// The first two places are for the lists, see set_list_memory()
#define UNUSED_PLACE 2

static SceGxmContext *recorder;

// Records a cell in the first color, then the calls, and then the cell to the right of it in the second color. The
// viewport is one cell further to the left than the one of a scene, so the second and the third cell of the vertices
// are the first two of the surface
static int record_with_calls(void (*calls)(void), const int colors[2], SceGxmCommandList *list) {
    int error = sceGxmBeginCommandList(recorder);
    if (error != 0)
        return error;
    set_list_state(recorder);
    const float half = LIST_SURFACE / 2.0f;
    sceGxmSetViewport(recorder, half - LIST_CELL, half, half, -half, 0, 1);
    error = draw_list_cell(recorder, 1, colors[0]);
    if (error == 0 && calls != NULL)
        calls();
    if (error == 0)
        error = reserve_list_uniforms(recorder, colors[1]);
    // The indices of the next cell, behind the vertices that the first draw set
    if (error == 0)
        error = sceGxmDraw(recorder, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, lists.indices + 4, 4);
    const int ended = render_end_list(recorder, list);
    return error != 0 ? error : ended;
}

// Prints whether the free memory of each kind starts in its ring after the list, behind what its two draws need. The
// test ends when it doesn't, because the list may be in other memory then, where the GPU doesn't find it
static void check_list_memory(const char *name, int place) {
    static const char *const kinds[LIST_RINGS] = { "commands", "vertex", "fragment" };
    // For each draw at least a word of commands, a matrix and a color
    static const unsigned int needed[LIST_RINGS] = { 2 * 4, 2 * 64, 2 * 16 };
    void *next[LIST_RINGS] = { NULL };
    const int errors[LIST_RINGS] = {
        sceGxmGetDeferredContextVdmBuffer(recorder, &next[LIST_COMMANDS]),
        sceGxmGetDeferredContextVertexBuffer(recorder, &next[LIST_VERTEX]),
        sceGxmGetDeferredContextFragmentBuffer(recorder, &next[LIST_FRAGMENT]),
    };
    int right = 1;
    for (int kind = 0; kind < LIST_RINGS; kind++) {
        const unsigned int ring = (unsigned int)list_ring(place, kind), start = (unsigned int)next[kind];
        const int used = start >= ring + needed[kind] && start <= ring + LIST_RING;
        PRINTF(errors[kind], "%s: get the %s memory after it", name, kinds[kind]);
        PRINTF(used, "%s: the list used its %s memory", name, kinds[kind]);
        right = right && errors[kind] == 0 && used;
    }
    if (!right)
        test_exit();
}

static void draw_with_calls(const char *name, int place, void (*calls)(void)) {
    static char host_memory[UNUSED_PLACE][SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE] __attribute__((aligned(16)));
    static SceGxmCommandList recorded[UNUSED_PLACE];
    static const int colors[UNUSED_PLACE][2] = { { LIST_RED, LIST_GREEN }, { LIST_GREEN, LIST_BLUE } };
    SceGxmCommandList *const list = &recorded[place];
    PRINT_NEEDED(create_list_context(host_memory[place], &recorder), "%s: create a deferred context", name);
    PRINT_NEEDED(set_list_memory(recorder, place), "%s: set the memory", name);
    PRINT_NEEDED(record_with_calls(calls, colors[place], list), "%s: record a list", name);
    check_list_memory(name, place);

    clear_list_surface();
    PRINT_NEEDED(render_begin_surface(lists.target, NULL, &lists.surface, NULL, LIST_SURFACE, LIST_SURFACE),
                 "%s: begin a scene", name);
    const int executed = sceGxmExecuteCommandList(render_context, list);
    PRINTF(executed, "%s: execute the list", name);
    end_list_scene(name);
    print_list_cells(name, executed);
    if (executed != 0)
        test_exit();
}

// The calls print their results, and end the test when one of them works
static void test_refused_calls(void (*calls)(void)) {
    set_up_lists();
    for (int i = 4; i < 8; i++)
        lists.indices[i] = i;
    draw_with_calls("without refused calls", 0, NULL);
    draw_with_calls("with refused calls", 1, calls);
}
