// How long a command list can be executed: until its memory is used again, also after its deferred context is gone.
//
// Every list draws one of four cells. A scene starts with an empty surface, executes some lists in order, and is over
// before the next one starts. A line has the first error of the scene and the colors of the four cells.
// - one list in three scenes
// - two lists of one context for the same cell, in both orders
// - lists that two contexts record at the same time, and all the lists so far
// - a list in the memory of older ones that aren't needed any more, from their context and from the other one
// - lists after their context was destroyed and its host memory was overwritten, and with the lists of a new context in
//   the same host memory
#include "command_lists.h"

static char host_memory[2][SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE] __attribute__((aligned(16)));
static SceGxmContext *contexts[2];

static void scene(const char *name, int count, SceGxmCommandList *const *executed) {
    int error = begin_list_scene(NULL, NULL);
    if (error == 0) {
        for (int i = 0; i < count && error == 0; i++) {
            error = sceGxmExecuteCommandList(render_context, executed[i]);
            // The test ends when the end of the scene fails too
            if (error != 0)
                PRINTF(error, "%s: execute list %d of the scene", name, i + 1);
        }
        end_list_scene(name);
    }
    print_list_cells(name, error);
}

#define SCENE(name, ...)                                                                                               \
    do {                                                                                                               \
        SceGxmCommandList *const executed[] = { __VA_ARGS__ };                                                         \
        scene(name, sizeof(executed) / sizeof(*executed), executed);                                                   \
    } while (0)

// Lists that both contexts record at the same time
static int record_both(SceGxmCommandList *first, SceGxmCommandList *second) {
    int error = sceGxmBeginCommandList(contexts[0]);
    if (error != 0)
        return error;
    error = sceGxmBeginCommandList(contexts[1]);
    if (error != 0) {
        sceGxmEndCommandList(contexts[0], first);
        return error;
    }
    set_list_state(contexts[0]);
    set_list_state(contexts[1]);
    error = draw_list_cell(contexts[0], 1, LIST_RED);
    if (error == 0)
        error = draw_list_cell(contexts[1], 2, LIST_BLUE);
    if (error == 0)
        error = draw_list_cell(contexts[0], 0, LIST_BLUE);
    const int second_end = render_end_list(contexts[1], second);
    const int first_end = render_end_list(contexts[0], first);
    return error != 0 ? error : first_end != 0 ? first_end : second_end;
}

// Destroys a context and overwrites what libgxm keeps in its host memory, which the lists don't need
static void destroy_context(int i) {
    list_step(i ? "destroy context 1" : "destroy context 0", sceGxmDestroyDeferredContext(contexts[i]));
    contexts[i] = NULL;
    sceClibMemset(host_memory[i], 0xFF, sizeof(host_memory[i]));
}

int main(void) {
    set_up_lists();
    list_step("create context 0", create_list_context(host_memory[0], &contexts[0]));
    list_step("create context 1", create_list_context(host_memory[1], &contexts[1]));

    static SceGxmCommandList a, b, c, d, e;
    list_step("memory for context 0", set_list_memory(contexts[0], 0));
    list_step("record A", record_list(contexts[0], 0, LIST_RED, &a));
    SCENE("A", &a);
    SCENE("A again", &a);
    SCENE("A once more", &a);
    list_step("record B behind it", record_list(contexts[0], 0, LIST_GREEN, &b));
    SCENE("A, B", &a, &b);
    SCENE("B, A", &b, &a);

    list_step("new memory for context 0", set_list_memory(contexts[0], 1));
    list_step("memory for context 1", set_list_memory(contexts[1], 2));
    list_step("record C and D at the same time", record_both(&c, &d));
    SCENE("C, D", &c, &d);
    SCENE("D", &d);
    SCENE("C, B, D", &c, &b, &d);

    list_step("the memory of A and B for context 0", set_list_memory(contexts[0], 0));
    list_step("record A again", record_list(contexts[0], 3, LIST_GREEN, &a));
    SCENE("A, C", &a, &c);
    list_step("the memory of A for context 1", set_list_memory(contexts[1], 0));
    list_step("record E there", record_list(contexts[1], 3, LIST_RED, &e));
    SCENE("E, D", &e, &d);

    destroy_context(0);
    SCENE("C without its context", &c);
    list_step("create a context in its host memory", create_list_context(host_memory[0], &contexts[0]));
    list_step("memory for it", set_list_memory(contexts[0], 3));
    list_step("record A with it", record_list(contexts[0], 3, LIST_BLUE, &a));
    SCENE("C, A", &c, &a);
    destroy_context(0);
    destroy_context(1);
    SCENE("C, A, D without any context", &c, &a, &d);
    SCENE("E without any context", &e);
    test_exit();
    return 0;
}
