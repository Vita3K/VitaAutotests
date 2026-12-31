// What a scene draws when it executes a command list that doesn't fit into the memory of its deferred context. The
// context then asks the callbacks of the app for new memory in the middle of the list, for each of the three kinds, so
// one list is in many pieces of memory.
//
// Each list draws the 4096 cells of cell_draws.h. The context starts without memory, and the callbacks give exactly
// what they are asked for, each time at another place. How often they run is up to libgxm, so it isn't printed. A case
// has the cells that were drawn, and the ones with the right color.
// - "one list": the context records a list, and a scene executes it
// - "the same list": another scene executes it again
// - "used memory": the context records a list with other colors, in pieces that start in the middle of the ones before
#include "../gxm/deferred_prototypes.h"
#include "cell_draws.h"

// The three kinds of memory of a deferred context, the first two are for the stages of cell_draws.h
enum { VERTEX = CELL_VERTEX, FRAGMENT = CELL_FRAGMENT, COMMANDS, KINDS };

// Enough for all pieces of one kind, a draw may take more than its uniforms
#define KIND_BYTES (2048 * KIB)
// Between two pieces, so that the end of one isn't the start of the next one
#define GAP_BYTES 64
// A context asks for at least 1 KiB, so this is in the middle of the first piece
#define MIDDLE 512

static SceGxmContext *deferred;
// The memory for each kind, and how much of it is given away
static char *memory[KINDS];
static unsigned int used[KINDS];
// The last piece of each kind
static cell_memory given[KINDS];

static void *give(int kind, SceSize requested, SceSize *size) {
    // The size may be any number when the implementation is wrong. The rounding below stays inside
    const unsigned int left = KIND_BYTES - used[kind];
    if (requested == 0 || left < 2 * GAP_BYTES || requested > left - 2 * GAP_BYTES) {
        *size = 0;
        return NULL;
    }
    char *const piece = memory[kind] + used[kind];
    used[kind] += (requested + GAP_BYTES + 15) & ~15u;
    given[kind] = (cell_memory){ piece, requested };
    *size = requested;
    return piece;
}

static void *commands_callback(void *args, SceSize requested, SceSize *size) {
    (void)args;
    return give(COMMANDS, requested, size);
}

static void *vertex_callback(void *args, SceSize requested, SceSize *size) {
    (void)args;
    return give(VERTEX, requested, size);
}

static void *fragment_callback(void *args, SceSize requested, SceSize *size) {
    (void)args;
    return give(FRAGMENT, requested, size);
}

static void set_up_context(void) {
    static char host_memory[SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE] __attribute__((aligned(16)));
    int error = 0;
    char *const pieces = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, KINDS * KIND_BYTES, &error);
    PRINT_NEEDED(error, "allocate the memory of the lists");
    for (int kind = 0; kind < KINDS; kind++)
        memory[kind] = pieces + kind * KIND_BYTES;

    const SceGxmDeferredContextParams params = {
        .hostMem = host_memory,
        .hostMemSize = sizeof(host_memory),
        .vdmCallback = commands_callback,
        .vertexCallback = vertex_callback,
        .fragmentCallback = fragment_callback,
    };
    const int created = sceGxmCreateDeferredContext(&params, &deferred);
    PRINT_NEEDED(created == 0 && deferred == NULL ? -1 : created, "create the deferred context");
}

// Records a list with all cells, in pieces of memory from start on
static int record_cells(int pattern, unsigned int start, SceGxmCommandList *list) {
    for (int kind = 0; kind < KINDS; kind++) {
        used[kind] = start;
        given[kind] = (cell_memory){ NULL, 0 };
    }
    // The context has no memory from an older list any more
    int error = sceGxmSetDeferredContextVdmBuffer(deferred, NULL, 0);
    if (error == 0)
        error = sceGxmSetDeferredContextVertexBuffer(deferred, NULL, 0);
    if (error == 0)
        error = sceGxmSetDeferredContextFragmentBuffer(deferred, NULL, 0);
    if (error == 0)
        error = sceGxmBeginCommandList(deferred);
    if (error != 0)
        return error;
    error = set_cell_state(deferred);
    for (int i = 0; i < CELLS * CELLS && error == 0; i++)
        error = draw_cell(deferred, given, pattern, i % CELLS, i / CELLS);
    const int ended = render_end_list(deferred, list);
    return error != 0 ? error : ended;
}

// Executes the list in a scene of its own, unless it couldn't be recorded
static void execute_cells(const char *name, int pattern, SceGxmCommandList *list, int error) {
    clear_cells();
    if (error == 0)
        error = begin_cell_scene(render_context);
    if (error == 0) {
        error = sceGxmExecuteCommandList(render_context, list);
        end_cell_scene(name, render_context, error);
        sceGxmFinish(render_context);
    }
    print_cells(name, pattern, error);
}

int main(void) {
    set_up_cells();
    set_up_context();

    SceGxmCommandList list;
    int error = record_cells(0, 0, &list);
    execute_cells("one list", 0, &list, error);
    execute_cells("the same list", 0, &list, error);

    error = record_cells(1, MIDDLE, &list);
    execute_cells("used memory", 1, &list, error);

    render_draw_into(NULL);
    PRINT("destroy the deferred context", sceGxmDestroyDeferredContext(deferred));
    test_exit();
    return 0;
}
