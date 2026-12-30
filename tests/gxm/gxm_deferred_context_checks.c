// The checks of sceGxmCreateDeferredContext and their order, without the ones for NULL. These have tests of their own,
// because a wrong implementation may crash on them: gxm_deferred_context_no_host_memory and the ones whose names start
// with gxm_deferred_context_null_.
// gxm_deferred_context_uninitialized and gxm_deferred_context_terminated have the call without an initialized libgxm,
// and gxm_deferred_context_destroy_checks has the function that destroys these contexts.
// The valid parameters are 2 KiB of host memory, three callbacks and no memory. Each case changes some of that, and a
// context that is made is destroyed. A creation that is refused has to leave its output as it was, or a line says that
// it didn't.
// - host memory: without a size, too small, a size or an address that is 1 or 2 bytes off a multiple of 4, some of that
//   together, and memory that starts 4 bytes later or is 4 bytes larger, which works
// - the memory for commands, vertices and fragments: the same cases, and the smallest one that works
// - two of these memories in the same place, two that overlap by 4 bytes, one in the middle of a larger one, and two
//   that touch, with the same size and with either one larger, for every pair in both orders
// - all three memories, first touching in both orders and then with each pair overlapping by 4 bytes
// - every pair of wrong parameters, with all three memories. A line has the last digit of each result when this
//   parameter is wrong together with each of the others, in the order of the lines. Two that give different errors
//   on their own show which one is checked first, two with the same error only that the call fails. A - is a pair
//   that isn't tested, because two overlaps always give the same error
#include "deferred_context.h"

static const char *const kind_names[KIND_COUNT] = { "commands", "vertex", "fragment" };

static void create_with_host_memory(const char *name, char *mem, SceSize size) {
    SceGxmDeferredContextParams params = valid_params();
    params.hostMem = mem;
    params.hostMemSize = size;
    create(name, &params);
}

static void create_with_memory(const char *name, int kind, char *mem, SceSize size) {
    SceGxmDeferredContextParams params = valid_params();
    set_memory(&params, kind, mem, size);
    char text[64];
    sceClibSnprintf(text, sizeof(text), "%s memory %s", kind_names[kind], name);
    create(text, &params);
}

// Two memories, the second one starts at an offset from the first
static void create_with_two(const char *name, int kind, SceSize size, int second, unsigned int offset,
                            SceSize second_size) {
    SceGxmDeferredContextParams params = valid_params();
    set_memory(&params, kind, memory, size);
    set_memory(&params, second, memory + offset, second_size);
    char text[64];
    sceClibSnprintf(text, sizeof(text), "%s and %s memory %s", kind_names[kind], kind_names[second], name);
    create(text, &params);
}

static void all_three(void) {
    SceGxmDeferredContextParams params = valid_params();
    for (int kind = 0; kind < KIND_COUNT; kind++)
        set_memory(&params, kind, memory + kind * SMALLEST, SMALLEST);
    create("all three memories, touching", &params);
    for (int kind = 0; kind < KIND_COUNT; kind++)
        set_memory(&params, kind, memory + (KIND_COUNT - 1 - kind) * SMALLEST, SMALLEST);
    create("all three memories, touching in the reverse order", &params);

    for (int apart = 0; apart < KIND_COUNT; apart++) {
        const int first = apart == COMMANDS ? VERTEX : COMMANDS;
        const int second = apart == FRAGMENT ? VERTEX : FRAGMENT;
        set_memory(&params, first, memory, SMALLEST);
        set_memory(&params, second, memory + SMALLEST - 4, SMALLEST);
        set_memory(&params, apart, memory + 4 * SMALLEST, SMALLEST);
        char text[64];
        sceClibSnprintf(text, sizeof(text), "%s and %s memory overlapping, %s memory apart", kind_names[first],
                        kind_names[second], kind_names[apart]);
        create(text, &params);
    }
}

// Creates contexts with two wrong parameters, which shows the one that is checked first when their errors differ. A
// line has the last digit of the errors 0x805B0001 to 0x805B000F for one of them together with each of the others
static void create_pairs(void) {
    for (int fault = 0; fault < NULL_CALLBACKS; fault++) {
        char line[320];
        int length = sceClibSnprintf(line, sizeof(line), "%s:", fault_names[fault]);
        int destroyed = 0;
        for (int other = 0; other < NULL_CALLBACKS && destroyed == 0; other++) {
            // Two overlaps give the same error, so the result wouldn't show which one is checked first
            if (fault != other && fault >= OVERLAPS && other >= OVERLAPS) {
                length += sceClibSnprintf(line + length, sizeof(line) - length, " -");
                continue;
            }
            const SceGxmDeferredContextParams params = wrong_params(FAULT(fault) | FAULT(other));
            char name[96];
            sceClibSnprintf(name, sizeof(name), "%s, %s", fault_names[fault], fault_names[other]);
            SceGxmContext *context;
            const unsigned int result = create_deferred_context(name, &params, &context);
            if (result > 0x805B0000 && result <= 0x805B000F)
                length += sceClibSnprintf(line + length, sizeof(line) - length, " %X", result & 0xF);
            else
                length += sceClibSnprintf(line + length, sizeof(line) - length, " 0x%08X", result);
            if (result == 0) {
                // Before the context is destroyed, so the output has the pair even when that crashes
                PRINTF(result, "%s: made a context", name);
                destroyed = sceGxmDestroyDeferredContext(context);
            }
        }
        length += sceClibSnprintf(line + length, sizeof(line) - length, "\n");
        test_output(line, length);
        if (destroyed != 0) {
            PRINT("destroy the last one", destroyed);
            test_exit();
        }
    }
}

int main(void) {
    set_up();
    const SceGxmDeferredContextParams params = valid_params();
    create("the valid parameters", &params);

    create_with_host_memory("host memory not aligned, size 0", host_memory + 2, 0);
    create_with_host_memory("host memory of size 0", host_memory, 0);
    create_with_host_memory("host memory of 2 KiB less 4 bytes", host_memory, HOST_SIZE - 4);
    create_with_host_memory("host memory of 2 KiB less 2 bytes", host_memory, HOST_SIZE - 2);
    create_with_host_memory("host memory of 2 KiB plus 1 byte", host_memory, HOST_SIZE + 1);
    create_with_host_memory("host memory of 2 KiB plus 2 bytes", host_memory, HOST_SIZE + 2);
    create_with_host_memory("host memory 1 byte in", host_memory + 1, HOST_SIZE);
    create_with_host_memory("host memory 2 bytes in", host_memory + 2, HOST_SIZE);
    create_with_host_memory("host memory 4 bytes in", host_memory + 4, HOST_SIZE);
    create_with_host_memory("host memory of 2 KiB plus 4 bytes", host_memory, HOST_SIZE + 4);

    for (int kind = 0; kind < KIND_COUNT; kind++) {
        create_with_memory("not aligned, size 0", kind, memory + 2, 0);
        create_with_memory("of size 0", kind, memory, 0);
        create_with_memory("of 1 KiB less 4 bytes", kind, memory, SMALLEST - 4);
        create_with_memory("of 1 KiB less 2 bytes", kind, memory, SMALLEST - 2);
        create_with_memory("of 1 KiB plus 1 byte", kind, memory, SMALLEST + 1);
        create_with_memory("of 1 KiB plus 2 bytes", kind, memory, SMALLEST + 2);
        create_with_memory("of 1 KiB, 1 byte in", kind, memory + 1, SMALLEST);
        create_with_memory("of 1 KiB, 2 bytes in", kind, memory + 2, SMALLEST);
        create_with_memory("of 1 KiB", kind, memory, SMALLEST);
        create_with_memory("of 1 KiB, 4 bytes in", kind, memory + 4, SMALLEST);
        create_with_memory("of 1 KiB plus 4 bytes", kind, memory, SMALLEST + 4);
    }

    for (int kind = 0; kind < KIND_COUNT; kind++) {
        for (int second = 0; second < KIND_COUNT; second++) {
            if (second == kind)
                continue;
            create_with_two("in the same place", kind, SMALLEST, second, 0, SMALLEST);
            create_with_two("touching", kind, SMALLEST, second, SMALLEST, SMALLEST);
            create_with_two("overlapping by 4 bytes", kind, SMALLEST, second, SMALLEST - 4, SMALLEST);
            create_with_two("touching, the first one of 3 KiB", kind, 3 * SMALLEST, second, 3 * SMALLEST, SMALLEST);
            create_with_two("touching, the second one of 3 KiB", kind, SMALLEST, second, SMALLEST, 3 * SMALLEST);
            create_with_two("in the middle of 3 KiB", kind, 3 * SMALLEST, second, SMALLEST, SMALLEST);
        }
    }

    all_three();
    const SceGxmDeferredContextParams apart = wrong_params(0);
    create("all three memories, apart", &apart);
    create_pairs();

    test_exit();
    return 0;
}
