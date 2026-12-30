// Checks which memory a deferred context asks its callbacks for when an app reserves default uniform buffers. The
// context starts without memory and its lists are never executed, so the GPU doesn't take part.
// - "begin": the start of a command list, which needs memory for commands only
// - "vertex" and "fragment": a small default uniform buffer, 64 bytes for the vertex program and 16 for the fragment
//   program
// - "vertex again": the same without a draw in between, and "after a draw" with one. The memory is large enough for
//   both buffers and the draw, so the second one has to be behind the first one there
// - "large": a program with 8 KiB of default uniforms, which don't fit into the memory of the calls before
// - "not aligned": the same again, when the callback gives an address that isn't aligned to 4 bytes
// - "small after": the small program again. No draw used the large buffer, so the small one is at the same place. It's
//   used by a draw, and the one after that draw has to be behind it in the same memory
// For each reservation it prints the result, how often its callback and the other two were called, the size that was
// asked for and where the buffer is in the memory of the callback. The test ends at the first one that fails, because
// the next ones go on behind it. gxm_deferred_callback_draws and the tests whose names start with
// gxm_deferred_callback_none_, gxm_deferred_callback_too_little_ and gxm_deferred_callback_begin_ have callbacks that
// give too little or nothing, and the ones whose names start with gxm_deferred_reserve_ have the errors of the
// reservations.
#include "deferred_memory.h"

int main(void) {
    set_up_memory_and_programs();
    set_up_large_program();
    begin_with_programs();

    void *last, *buffer;
    start_case(ROOM);
    reserve_needed("vertex", VERTEX, needed[VERTEX], &last);
    start_case(ENOUGH);
    reserve_needed("vertex again", VERTEX, needed[VERTEX], &buffer);
    PRINT("vertex again: the same buffer", buffer == last);
    start_case(ENOUGH);
    reserve_needed("fragment", FRAGMENT, needed[FRAGMENT], &buffer);
    PRINT_NEEDED(draw(), "draw");
    reserve_behind("vertex after a draw", VERTEX, &last);

    sceGxmSetVertexProgram(deferred, large_vertex);
    start_case(ENOUGH);
    reserve_needed("large", VERTEX, LARGE_BYTES, &buffer);

    sceGxmSetVertexProgram(deferred, small_vertex);
    start_case(ENOUGH);
    reserve_needed("small after large", VERTEX, needed[VERTEX], &buffer);
    PRINT_NEEDED(draw(), "small after large: draw");
    last = buffer;
    reserve_behind("vertex after that draw", VERTEX, &last);

    // The memory has no room for the large program any more
    sceGxmSetVertexProgram(deferred, large_vertex);
    start_case(NOT_ALIGNED);
    reserve_needed("not aligned", VERTEX, LARGE_BYTES, &buffer);

    sceGxmSetVertexProgram(deferred, small_vertex);
    start_case(NONE);
    reserve_needed("small after not aligned", VERTEX, needed[VERTEX], &last);
    // The draw may need more memory of the other kinds
    start_case(ENOUGH);
    answers[VERTEX] = NONE;
    PRINT_NEEDED(draw(), "small after not aligned: draw");
    reserve_behind("vertex after the last draw", VERTEX, &last);
    // The end of the list may need more memory for commands
    start_case(ENOUGH);
    end_and_destroy();
    test_exit();
    return 0;
}
