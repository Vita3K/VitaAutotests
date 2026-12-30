// Draws in a list of a deferred context until the memory for commands is used up and the callback for it gives nothing,
// so a draw fails. The memory for commands is 8 KiB from the app. The uniforms are in memory of the callbacks, which
// give more of it, so nothing else can run out. Each draw has its uniform buffers behind the ones of the draw before it
// or in new memory. The context has recorded a list in memory of its callbacks before, so the memory that is used up
// isn't its first one. How many draws fit is up to libgxm, so it isn't printed, and neither is how often they need more
// memory for uniforms. The first list ends after the failed draw, and less memory for commands is left behind it than
// the callback was asked for. Then a new context does the same in the same memory, but without this draw. The commands
// of the first list have to end at the same place or behind it. The last list goes on after its failed draw, when the
// callback gives memory. The lists are never executed, so the GPU doesn't take part. gxm_deferred_callback_none_vertex
// and gxm_deferred_callback_none_fragment have reservations that fail, and gxm_deferred_callback_begin_none has the
// start of a list.
#include "deferred_memory.h"

#define COMMANDS_BYTES (8 * KIB)
// A draw takes at least a word of commands
#define MAX_DRAWS (COMMANDS_BYTES / 4)

// Whether a place with room for these bytes is in the memory that the context got last, at a multiple of 4, and behind
// the uniform buffer of the last draw when that one is there too
static int is_next(int kind, const void *place, unsigned int bytes, const void *last) {
    if (!is_in_memory(kind, place, bytes))
        return 0;
    const unsigned int start = (unsigned int)given[kind], end = (unsigned int)ends[kind], before = (unsigned int)last;
    return before < start || before >= end || (unsigned int)place >= before + needed[kind];
}

// Reserves the uniform buffers of the next draw. Returns whether that works, both are at a right place, and the
// callback for commands wasn't called
static int reserve_next(void *const last[KIND_COUNT], void *buffers[KIND_COUNT]) {
    for (int kind = VERTEX; kind < KIND_COUNT; kind++) {
        buffers[kind] = NULL;
        if (reserve_buffer(kind, &buffers[kind]) != 0 || calls[COMMANDS] != 0)
            return 0;
        if (!is_next(kind, buffers[kind], needed[kind], last[kind]))
            return 0;
    }
    return 1;
}

// Creates a context that has recorded a list in memory of its callbacks. All of these contexts get the same memory.
// Gives where a uniform buffer would be that ends where the memory is free after this list
static void start_context(void *last[KIND_COUNT]) {
    char *places[KIND_COUNT];
    record_in_callback_memory(places);
    last[COMMANDS] = NULL;
    for (int kind = VERTEX; kind < KIND_COUNT; kind++)
        last[kind] = places[kind] - needed[kind];
}

// Starts a list in the memory for commands of the app and records this many draws, or fewer when one fails. The
// callback for commands gives nothing. Gives the result of the last draw and the uniform buffers of the last one that
// worked, and returns how many worked
static int record_draws(const char *name, int most, void *last[KIND_COUNT], int *error) {
    set_needed(name, COMMANDS, own_memory, COMMANDS_BYTES);
    start_case(PLENTY);
    answers[COMMANDS] = NONE;
    PRINT_NEEDED(sceGxmBeginCommandList(deferred), "%s: begin", name);
    sceGxmSetVertexProgram(deferred, small_vertex);
    sceGxmSetFragmentProgram(deferred, fragment);
    PRINT_NEEDED(sceGxmSetVertexStream(deferred, 0, vertices), "%s: set the vertex stream", name);

    int draws = 0, reserved = 1;
    *error = 0;
    while (draws < most) {
        void *buffers[KIND_COUNT] = { NULL };
        reserved = reserve_next(last, buffers);
        if (reserved)
            *error = draw();
        // The next call could write to memory that isn't there
        if (!reserved || *error != 0 || calls[COMMANDS] != 0)
            break;
        sceClibMemcpy(last, buffers, sizeof(buffers));
        draws++;
    }
    PRINTF(draws > 0, "%s: at least one draw works", name);
    PRINTF(reserved, "%s: the uniforms of each draw are behind the ones before or in new memory", name);
    if (draws == 0 || !reserved)
        test_exit();
    return draws;
}

// The same until a draw needs more memory for commands and gets nothing. The test ends when no draw fails
static int draw_until_full(const char *name, void *last[KIND_COUNT]) {
    int error;
    const int draws = record_draws(name, MAX_DRAWS + 1, last, &error);
    char text[64];
    sceClibSnprintf(text, sizeof(text), "%s, draw without memory", name);
    PRINT_REFUSED(error, "%s: result", text);
    print_own_calls(text, COMMANDS);
    return draws;
}

// Ends a list, and returns where the free memory for commands starts after it. The test ends when that isn't in the
// memory of the list and behind what this many draws need, or when the one for uniforms isn't behind the last draw
static char *end_draws(const char *name, int draws, void *const last[KIND_COUNT]) {
    SceGxmCommandList list;
    PRINT_NEEDED(render_end_list(deferred, &list), "%s: end it", name);
    void *places[KIND_COUNT] = { deferred, deferred, deferred };
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        PRINT_NEEDED(get_memory(deferred, kind, &places[kind]), "%s: get the %s memory after it", name,
                     kind_names[kind]);
        // A failed draw may have got new memory for its uniforms
        const int right = kind == COMMANDS
                              ? is_used(kind, given[kind] + (draws - 1) * needed[kind], places[kind])
                              : is_next(kind, places[kind], 0, last[kind]);
        PRINTF(right, "%s: it starts behind the last draw%s", name, kind == COMMANDS ? "" : " or in new memory");
        if (!right)
            test_exit();
    }
    return places[COMMANDS];
}

int main(void) {
    set_up_memory_and_programs();
    void *last[KIND_COUNT], *buffers[KIND_COUNT];
    start_context(last);
    const int draws = draw_until_full("first list", last);
    const SceSize asked = requests[COMMANDS];
    char *const end = end_draws("first list", draws, last);
    const SceSize left = ends[COMMANDS] - end;
    PRINT("first list: less is left for commands behind it than the callback was asked for", left < asked);
    PRINT_NEEDED(sceGxmDestroyDeferredContext(deferred), "destroy the context");

    int error;
    start_context(last);
    const int same = record_draws("without the failed draw", draws, last, &error);
    PRINT_NEEDED(same == draws ? error : -1, "without the failed draw: all other draws work");
    PRINT_NEEDED(reserve_next(last, buffers) ? 0 : -1, "without the failed draw: reserve its uniforms");
    const char *const same_end = end_draws("without the failed draw", draws, last);
    PRINT("the failed draw didn't move the end of the commands back", end >= same_end);

    draw_until_full("last list", last);
    start_case(PLENTY);
    PRINT_NEEDED(reserve_next(last, buffers) ? 0 : -1, "draw again: reserve the next uniforms");
    PRINT_NEEDED(draw(), "draw again: result");
    print_own_calls("draw again", COMMANDS);
    end_after_draw(buffers);
    test_exit();
    return 0;
}
