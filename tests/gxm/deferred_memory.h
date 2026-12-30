// A deferred context whose memory callbacks count their calls, and programs with default uniforms to draw with, for the
// tests about the memory of deferred contexts.
#pragma once

#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "deferred_prototypes.h"
#include "render.h"
#include "test.h"

#define KIB 0x400
#define CALLBACK_BYTES (1024 * KIB)
#define OWN_BYTES (256 * KIB)
// Between two places in own_memory, so that the end of one isn't the start of the next one
#define GAP_BYTES 64
// Where own_memory has room behind the memory of a context
#define OTHER_PLACE (KIND_COUNT * (KIND_BYTES + GAP_BYTES))
#define LARGE_WORDS 2048
#define LARGE_BYTES (LARGE_WORDS * 4)
// Enough memory of each kind for all lists of a test
#define KIND_BYTES (16 * KIB)
// Enough for a draw with the small programs and what follows it, but too little for the large one behind that draw
#define ROOM_BYTES (8 * KIB)
// More lists with a draw than fit into 1 KiB of any kind
#define MAX_LISTS 1000

// The three kinds of memory of a deferred context
enum { COMMANDS, VERTEX, FRAGMENT, KIND_COUNT };

static const char *const kind_names[KIND_COUNT] = { "commands", "vertex", "fragment" };

// How a callback answers. ENOUGH is exactly what it was asked for, ROOM is at least ROOM_BYTES, and PLENTY is at least
// KIND_BYTES
typedef enum answer {
    ENOUGH,
    ROOM,
    PLENTY,
    TOO_LITTLE,
    NONE,
    NOT_ALIGNED,
} answer;

static answer answers[KIND_COUNT];
static int calls[KIND_COUNT];
// What the last call was asked for
static SceSize requests[KIND_COUNT];
// The memory of each kind that the context got last, from its creation, a set function or a callback, and where it
// ends. TOO_LITTLE doesn't count, because the context has to refuse it
static char *given[KIND_COUNT], *ends[KIND_COUNT];

static SceGxmContext *deferred;
// The memory that the callbacks give away, and memory for the test itself
static char *callback_memory, *own_memory;
static unsigned int callback_memory_used;
// Programs with 64 bytes and with 8 KiB of default uniforms, and one with 16 bytes
static SceGxmVertexProgram *small_vertex, *large_vertex;
static SceGxmFragmentProgram *fragment;
static float *vertices;
static unsigned short *indices;

// The context has this memory of a kind from here on, or none when place is NULL
static void set_range(int kind, void *place, unsigned int size) {
    given[kind] = place;
    ends[kind] = place == NULL ? NULL : given[kind] + size;
}

static void *give(int kind, SceSize requested, SceSize *size) {
    calls[kind]++;
    requests[kind] = requested;
    const SceSize least = answers[kind] == PLENTY ? KIND_BYTES : answers[kind] == ROOM ? ROOM_BYTES : 0;
    const SceSize bytes = requested < least ? least : requested;
    // The size may be any number when the implementation is wrong, so nothing is added to it or taken from it before
    // this check. What is left is a multiple of 16, so rounding up to 16 below stays inside
    const unsigned int left = CALLBACK_BYTES - callback_memory_used;
    if (answers[kind] == NONE || left < 16 || bytes < 4 || bytes > left - 16) {
        *size = 0;
        return NULL;
    }
    char *const place = callback_memory + callback_memory_used;
    callback_memory_used += (bytes + 16 + 15) & ~15u;
    if (answers[kind] == TOO_LITTLE) {
        *size = bytes - 4;
        return place;
    }
    set_range(kind, place + (answers[kind] == NOT_ALIGNED ? 2 : 0), bytes);
    *size = bytes;
    return given[kind];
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

static void start_case(answer all) {
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        answers[kind] = all;
        calls[kind] = 0;
    }
}

// The parameters of a context that starts without memory
static SceGxmDeferredContextParams context_params(void) {
    static char host_memory[SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE] __attribute__((aligned(16)));
    SceGxmDeferredContextParams params = { 0 };
    params.hostMem = host_memory;
    params.hostMemSize = sizeof(host_memory);
    params.vdmCallback = commands_callback;
    params.vertexCallback = vertex_callback;
    params.fragmentCallback = fragment_callback;
    return params;
}

static SceGxmVertexProgram *make_vertex_program(const SceGxmProgram *program, int *error) {
    SceGxmVertexAttribute attributes[2] = {
        { .streamIndex = 0, .offset = 0, .format = SCE_GXM_ATTRIBUTE_FORMAT_F32, .componentCount = 3 },
        { .streamIndex = 0, .offset = 12, .format = SCE_GXM_ATTRIBUTE_FORMAT_U8N, .componentCount = 4 },
    };
    const SceGxmProgramParameter *const position = sceGxmProgramFindParameterByName(program, "aPosition");
    const SceGxmProgramParameter *const color = sceGxmProgramFindParameterByName(program, "aColor");
    if (position == NULL || color == NULL) {
        *error = -1;
        return NULL;
    }
    attributes[0].regIndex = sceGxmProgramParameterGetResourceIndex(position);
    attributes[1].regIndex = sceGxmProgramParameterGetResourceIndex(color);
    const SceGxmVertexStream stream = { sizeof(render_color_vertex), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    return render_vertex_program_from(program, attributes, 2, &stream, 1, error);
}

static void set_up_memory_and_programs(void) {
    PRINT_NEEDED(render_init(), "set up rendering");

    int error = 0;
    callback_memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                            CALLBACK_BYTES + OWN_BYTES + 4 * KIB, &error);
    PRINT_NEEDED(error, "allocate the memory");
    own_memory = callback_memory + CALLBACK_BYTES;
    vertices = (float *)(own_memory + OWN_BYTES);
    indices = (unsigned short *)(own_memory + OWN_BYTES + KIB);
    sceClibMemset(callback_memory, 0, CALLBACK_BYTES + OWN_BYTES + 4 * KIB);

    small_vertex = make_vertex_program(color_v_gxp, &error);
    PRINT_NEEDED(error, "make the vertex program");
    fragment = render_program_from(clear_f_gxp, color_v_gxp, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                   SCE_GXM_MULTISAMPLE_NONE, &error);
    PRINT_NEEDED(error, "make the fragment program");
    PRINT("default uniforms of the vertex program", sceGxmProgramGetDefaultUniformBufferSize(color_v_gxp));
    PRINT("default uniforms of the fragment program", sceGxmProgramGetDefaultUniformBufferSize(clear_f_gxp));
}

// The large program, a copy of the small one that asks for more default uniforms than it uses
static inline void set_up_large_program(void) {
    static unsigned int program_data[2 * KIB / 4];
    if (color_v_gxp_size <= sizeof(program_data))
        sceClibMemcpy(program_data, color_v_gxp, color_v_gxp_size);
    // How many words of default uniforms the program has, 16 for its matrix. This is 0 when nothing was copied
    unsigned int *const uniform_words = &program_data[0x64 / 4];
    PRINT_NEEDED(*uniform_words == 16 ? 0 : -1, "copy the vertex program");
    *uniform_words = LARGE_WORDS;
    const SceGxmProgram *const program = (const SceGxmProgram *)program_data;
    int error = 0;
    large_vertex = make_vertex_program(program, &error);
    PRINT_NEEDED(error, "make the large vertex program");
    PRINT("default uniforms of the large vertex program", sceGxmProgramGetDefaultUniformBufferSize(program));
}

// Where the memory with this index starts, when all of them have this size
static inline char *own_place(int index, unsigned int size) {
    return own_memory + index * (size + GAP_BYTES);
}

static int draw(void) {
    return sceGxmDraw(deferred, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, 3);
}

static inline int set_memory(SceGxmContext *context, int kind, void *mem, unsigned int size) {
    if (kind == COMMANDS)
        return sceGxmSetDeferredContextVdmBuffer(context, mem, size);
    return kind == VERTEX ? sceGxmSetDeferredContextVertexBuffer(context, mem, size)
                          : sceGxmSetDeferredContextFragmentBuffer(context, mem, size);
}

static inline int get_memory(const SceGxmContext *context, int kind, void **mem) {
    if (kind == COMMANDS)
        return sceGxmGetDeferredContextVdmBuffer(context, mem);
    return kind == VERTEX ? sceGxmGetDeferredContextVertexBuffer(context, mem)
                          : sceGxmGetDeferredContextFragmentBuffer(context, mem);
}

// Creates the context. The calls of the callbacks count from here on. The test ends when the creation fails
static inline void create_context(const SceGxmDeferredContextParams *params) {
    // What an earlier context had doesn't count any more, and the callbacks can give their memory again
    deferred = NULL;
    set_range(COMMANDS, params->vdmRingBufferMem, params->vdmRingBufferMemSize);
    set_range(VERTEX, params->vertexRingBufferMem, params->vertexRingBufferMemSize);
    set_range(FRAGMENT, params->fragmentRingBufferMem, params->fragmentRingBufferMemSize);
    callback_memory_used = 0;
    start_case(ENOUGH);
    const int error = sceGxmCreateDeferredContext(params, &deferred);
    PRINT_NEEDED(error == 0 && deferred == NULL ? -1 : error, "create a context");
}

// Creates the context with memory of its own, size bytes of each kind, and gives where the memory starts
static inline void create_with_memory(unsigned int size, char *places[KIND_COUNT]) {
    for (int kind = 0; kind < KIND_COUNT; kind++)
        places[kind] = own_place(kind, size);
    SceGxmDeferredContextParams params = context_params();
    params.vdmRingBufferMem = places[COMMANDS];
    params.vdmRingBufferMemSize = size;
    params.vertexRingBufferMem = places[VERTEX];
    params.vertexRingBufferMemSize = size;
    params.fragmentRingBufferMem = places[FRAGMENT];
    params.fragmentRingBufferMemSize = size;
    create_context(&params);
}

// Gives the context memory of one kind, or takes it away with NULL and 0. The test ends when that fails
static inline void set_needed(const char *name, int kind, char *place, unsigned int size) {
    PRINT_NEEDED(set_memory(deferred, kind, place, size), "%s: set the %s memory", name, kind_names[kind]);
    set_range(kind, place, size);
}

// The same for size bytes of each kind at these places
static inline void set_all(const char *name, char *const places[KIND_COUNT], unsigned int size) {
    for (int kind = 0; kind < KIND_COUNT; kind++)
        set_needed(name, kind, places[kind], size);
}

// Prints whether the get functions say that the free memory starts at these places. No memory starts at the context, so
// a function that gives nothing shows. The test ends when one of them is wrong, because the next list would be recorded
// in memory that the context shouldn't use
static inline void print_free(const char *name, char *const places[KIND_COUNT]) {
    int right = 1;
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        void *place = deferred;
        const int error = get_memory(deferred, kind, &place);
        PRINTF(error, "%s: get the %s memory", name, kind_names[kind]);
        PRINTF(place == places[kind], "%s: its free part starts at the expected place", name);
        right = right && error == 0 && place == places[kind];
    }
    if (!right)
        test_exit();
}

// What a list with a draw needs at least of each kind: a word of commands, and the uniforms of the small programs
static const unsigned int needed[KIND_COUNT] = { 4, 64, 16 };

// Whether a uniform buffer of this size is completely in the memory that the context got last, at a multiple of 4. A
// wrong one may be anywhere
static inline int is_in_memory(int kind, const void *buffer, unsigned int size) {
    const unsigned int start = (unsigned int)given[kind], end = (unsigned int)ends[kind], at = (unsigned int)buffer;
    return start != 0 && at >= start && at <= end && end - at >= size && at % 4 == 0;
}

// Reserves the uniform buffer of the vertex or the fragment program. When the output is NULL before and after that, a
// result of 0 becomes -1, because there is no buffer
static inline int reserve_buffer(int kind, void **buffer) {
    const int was_empty = *buffer == NULL;
    const int error = kind == VERTEX ? sceGxmReserveVertexDefaultUniformBuffer(deferred, buffer)
                                     : sceGxmReserveFragmentDefaultUniformBuffer(deferred, buffer);
    return error == 0 && was_empty && *buffer == NULL ? -1 : error;
}

// Draws with the small programs that are set in the list, and gives the uniform buffers that it reserved. Like the next
// ones it stops at the first result that isn't 0 and returns it, so a wrong one is printed. A result of 0 becomes -1
// when a buffer isn't in the memory of the context
static inline int reserve_and_draw(void *buffers[KIND_COUNT]) {
    buffers[VERTEX] = buffers[FRAGMENT] = NULL;
    for (int kind = VERTEX; kind < KIND_COUNT; kind++) {
        const int error = reserve_buffer(kind, &buffers[kind]);
        if (error != 0)
            return error;
        if (!is_in_memory(kind, buffers[kind], needed[kind]))
            return -1;
    }
    return draw();
}

// The same, and sets the small programs and the vertices before it
static inline int draw_with_uniforms(void *buffers[KIND_COUNT]) {
    sceGxmSetVertexProgram(deferred, small_vertex);
    sceGxmSetFragmentProgram(deferred, fragment);
    const int result = sceGxmSetVertexStream(deferred, 0, vertices);
    return result != 0 ? result : reserve_and_draw(buffers);
}

// Draws and ends the list, also when the draw failed
static inline int draw_and_end(void *buffers[KIND_COUNT]) {
    const int result = draw_with_uniforms(buffers);
    SceGxmCommandList list;
    const int end = render_end_list(deferred, &list);
    return result != 0 ? result : end;
}

static inline int record_list(void *buffers[KIND_COUNT]) {
    const int begin = sceGxmBeginCommandList(deferred);
    return begin != 0 ? begin : draw_and_end(buffers);
}

// Where a list can use the memory that is free from this place on
static inline unsigned int aligned(const char *place) {
    return ((unsigned int)place + 3) & ~3u;
}

// Whether a list with a draw used the memory of this kind between two places: far enough for what it needs at least,
// and both of them are in the memory that the context got last, so it didn't go on in other memory
static inline int is_used(int kind, const char *from, const void *to) {
    const unsigned int start = (unsigned int)given[kind], end = (unsigned int)ends[kind];
    const unsigned int first = aligned(from), next = (unsigned int)to;
    return start != 0 && (unsigned int)from >= start && first >= start && first <= next && next <= end &&
           next - first >= needed[kind];
}

// Prints whether the free memory starts behind the places of from after a list with a draw, in the same memory. Gives
// where it starts, and returns whether all of that is right
static inline int print_used(const char *name, char *const from[KIND_COUNT], char *places[KIND_COUNT]) {
    int right = 1;
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        void *place = deferred;
        const int error = get_memory(deferred, kind, &place);
        const int used = is_used(kind, from[kind], place);
        PRINTF(error, "%s: get the %s memory after it", name, kind_names[kind]);
        PRINTF(used, "%s: the list used %s memory there", name, kind_names[kind]);
        right = right && error == 0 && used;
        places[kind] = place;
    }
    return right;
}

// Prints whether the uniform buffers of a list with a draw are at the places of from, what print_used() prints, and how
// often the callbacks were called for the list. Gives where the free memory starts after it. The test ends when one of
// these places is wrong
static inline void print_list(const char *name, void *const buffers[KIND_COUNT], char *const from[KIND_COUNT],
                              char *places[KIND_COUNT]) {
    int right = 1;
    for (int kind = VERTEX; kind < KIND_COUNT; kind++) {
        const int there = (unsigned int)buffers[kind] == aligned(from[kind]);
        PRINTF(there, "%s: %s uniforms at the expected place", name, kind_names[kind]);
        right = right && there;
    }
    right = print_used(name, from, places) && right;
    for (int kind = 0; kind < KIND_COUNT; kind++)
        PRINTF(calls[kind], "%s: calls of the %s callback", name, kind_names[kind]);
    if (!right)
        test_exit();
}

// Records a list with a draw, whose memory has to start at the places of from, and gives where the free memory starts
// after it. For memory of the callbacks from is given, which they fill. They give plenty, so that how much memory a
// draw takes doesn't decide whether the next lists call them again. The test ends when the list can't be recorded
static inline void record_from(const char *name, char *const from[KIND_COUNT], char *places[KIND_COUNT]) {
    start_case(PLENTY);
    void *buffers[KIND_COUNT] = { NULL };
    PRINT_NEEDED(record_list(buffers), "%s: record a list", name);
    print_list(name, buffers, from, places);
}

// Creates a context with memory of its own and records a list there. Gives where the free memory of each kind starts
// after it
static inline void record_in_own_memory(char *places[KIND_COUNT]) {
    create_with_memory(KIND_BYTES, places);
    record_from("before it", places, places);
}

// The same for a context without memory of its own, which gets some from its callbacks for the list
static inline void record_in_callback_memory(char *places[KIND_COUNT]) {
    const SceGxmDeferredContextParams params = context_params();
    create_context(&params);
    record_from("before it", given, places);
}

// Shows that the context goes on at these places, which are the ones of its last list. Gives the ones after a new list
static inline void print_goes_on(const char *name, char *places[KIND_COUNT]) {
    print_free(name, places);
    record_from(name, places, places);
}

static inline int all_calls(void) {
    return calls[COMMANDS] + calls[VERTEX] + calls[FRAGMENT];
}

// Prints how often the callbacks were called since start_case(), after a call that is refused before it needs memory.
// The test ends when one was called, because the context may have other memory then
static inline void print_no_calls(void) {
    PRINT_NEEDED(all_calls(), "calls of the callbacks");
}

// Prints how often the callback of this kind was called, and what it was asked for
static inline void print_own_calls(const char *name, int kind) {
    PRINTF(calls[kind], "%s: calls of the %s callback", name, kind_names[kind]);
    if (calls[kind] > 0)
        PRINTF(requests[kind], "%s: bytes it was asked for", name);
}

// The same, and how often the other callbacks were called
static inline void print_calls(const char *name, int kind) {
    print_own_calls(name, kind);
    PRINTF(all_calls() - calls[kind], "%s: calls of the other callbacks", name);
}

// Reserves the uniform buffer of the vertex or the fragment program, which has this size. Prints the result, the calls
// and where it is in the memory that the context got last. The test ends when that fails, or when the buffer isn't
// completely in this memory
static inline void reserve_needed(const char *name, int kind, unsigned int size, void **buffer) {
    *buffer = NULL;
    const int error = reserve_buffer(kind, buffer);
    PRINTF(error, "%s: result", name);
    print_calls(name, kind);
    if (error != 0)
        test_exit();
    const int inside = is_in_memory(kind, *buffer, size);
    // A place outside of the memory would be another number in each run
    PRINTF(inside ? (char *)*buffer - given[kind] : -1, "%s: place in the memory", name);
    if (!inside)
        test_exit();
}

// Whether two uniform buffers of a small program are both in the memory that the context got last, the second one
// behind the first
static inline int is_behind(int kind, const void *second, const void *first) {
    const unsigned int size = needed[kind];
    return is_in_memory(kind, first, size) && is_in_memory(kind, second, size) &&
           (unsigned int)second >= (unsigned int)first + size;
}

// Creates a context without memory, starts a list and sets the small programs. The context has no memory for uniforms
// after that: the test ends when their callbacks were called since before the creation, because the next reservation
// may not need them then
static inline void begin_with_programs(void) {
    const SceGxmDeferredContextParams params = context_params();
    create_context(&params);
    PRINT("calls of the callbacks for the creation", all_calls());
    const int error = sceGxmBeginCommandList(deferred);
    PRINT("begin: result", error);
    print_calls("begin", COMMANDS);
    if (error != 0)
        test_exit();
    sceGxmSetVertexProgram(deferred, small_vertex);
    sceGxmSetFragmentProgram(deferred, fragment);
    PRINT_NEEDED(sceGxmSetVertexStream(deferred, 0, vertices), "set the vertex stream");
    PRINT_NEEDED(calls[VERTEX] + calls[FRAGMENT],
                 "calls of the callbacks for uniforms before the first reservation");
}

// Creates a context without memory, starts a list and sets these programs, or none of a kind for NULL. all_calls()
// counts from here on
static inline void begin_list_with(SceGxmVertexProgram *vertex_program, SceGxmFragmentProgram *fragment_program) {
    const SceGxmDeferredContextParams params = context_params();
    create_context(&params);
    PRINT_NEEDED(sceGxmBeginCommandList(deferred), "begin a list");
    if (vertex_program != NULL)
        sceGxmSetVertexProgram(deferred, vertex_program);
    if (fragment_program != NULL)
        sceGxmSetFragmentProgram(deferred, fragment_program);
    start_case(ENOUGH);
}

static inline void end_and_destroy(void) {
    SceGxmCommandList list;
    PRINT_NEEDED(render_end_list(deferred, &list), "end the command list");
    PRINT("destroy the context", sceGxmDestroyDeferredContext(deferred));
}

// Ends the list after a draw with these uniform buffers, and prints whether its free memory starts behind them, so the
// draw used them
static inline void end_after_draw(void *const last[KIND_COUNT]) {
    SceGxmCommandList list;
    PRINT_NEEDED(render_end_list(deferred, &list), "end the command list");
    char *const from[KIND_COUNT] = { given[COMMANDS], last[VERTEX], last[FRAGMENT] };
    char *places[KIND_COUNT];
    print_used("the list", from, places);
    PRINT("destroy the context", sceGxmDestroyDeferredContext(deferred));
}

// Reserves the next uniform buffer of a small program, after a draw used the last one, and gives it. The memory has
// room for it, so it has to be behind the last one there, without a call of the callback. The test ends when it's
// somewhere else
static inline void reserve_behind(const char *name, int kind, void **last) {
    start_case(NONE);
    void *buffer = NULL;
    const int error = reserve_buffer(kind, &buffer);
    PRINTF(error, "%s: result", name);
    print_calls(name, kind);
    const int behind = error == 0 && is_behind(kind, buffer, *last);
    PRINTF(behind, "%s: behind the last buffer in the same memory", name);
    if (!behind)
        test_exit();
    *last = buffer;
}

// Reserves a uniform buffer that needs new memory, when only the callback for this memory gives too little or nothing.
// It has to fail and leave its output as it was. The test ends when it works, because the next calls could write to
// memory that isn't there
static inline void reserve_fails(const char *name, int kind, answer wrong) {
    start_case(ENOUGH);
    answers[kind] = wrong;
    // No uniform buffer starts at the context
    void *buffer = deferred;
    const int error = reserve_buffer(kind, &buffer);
    PRINTF(error, "%s: result", name);
    PRINTF(buffer == deferred, "%s: the output stays as it was", name);
    print_calls(name, kind);
    if (error >= 0)
        test_exit();
}

// Draws with the first uniform buffers of the small programs, which the callbacks have to give memory for
static inline void draw_first(void *last[KIND_COUNT]) {
    for (int kind = VERTEX; kind < KIND_COUNT; kind++) {
        start_case(ROOM);
        reserve_needed(kind_names[kind], kind, needed[kind], &last[kind]);
    }
    PRINT_NEEDED(draw(), "draw");
}

// Draws again with the next uniform buffers of the small programs, which have to be behind the last ones
static inline void draw_behind(void *last[KIND_COUNT]) {
    reserve_behind("next vertex", VERTEX, &last[VERTEX]);
    reserve_behind("next fragment", FRAGMENT, &last[FRAGMENT]);
    start_case(ENOUGH);
    PRINT_NEEDED(draw(), "draw again");
}

// The first fragment uniform buffer of a context, when the callback gives too little or nothing for it. The list goes
// on: the same reservation works when there is memory, and two draws work
static inline void reserve_fragment_without_memory(answer wrong) {
    begin_with_programs();
    void *last[KIND_COUNT];
    start_case(ROOM);
    reserve_needed("vertex", VERTEX, needed[VERTEX], &last[VERTEX]);
    reserve_fails("fragment without memory", FRAGMENT, wrong);
    start_case(ROOM);
    reserve_needed("fragment", FRAGMENT, needed[FRAGMENT], &last[FRAGMENT]);
    PRINT_NEEDED(draw(), "draw");
    draw_behind(last);
    end_after_draw(last);
}

// A vertex uniform buffer that is too large for what a draw left, when the callback gives too little or nothing for it.
// The memory of that draw is the second one of the context, because a large buffer before it didn't fit into the first
// one. The list goes on in this second memory with the small programs
static inline void reserve_vertex_without_memory(answer wrong) {
    begin_with_programs();
    void *last[KIND_COUNT], *buffer;
    draw_first(last);

    // No draw uses the large buffer, so the small one after it is at the start of the new memory
    sceGxmSetVertexProgram(deferred, large_vertex);
    start_case(ROOM);
    reserve_needed("large", VERTEX, LARGE_BYTES, &buffer);
    sceGxmSetVertexProgram(deferred, small_vertex);
    start_case(NONE);
    reserve_needed("vertex in the new memory", VERTEX, needed[VERTEX], &last[VERTEX]);
    reserve_behind("fragment behind the last one", FRAGMENT, &last[FRAGMENT]);
    start_case(ENOUGH);
    PRINT_NEEDED(draw(), "draw with the new memory");

    sceGxmSetVertexProgram(deferred, large_vertex);
    reserve_fails("large without memory", VERTEX, wrong);
    sceGxmSetVertexProgram(deferred, small_vertex);
    draw_behind(last);
    end_after_draw(last);
}

// Reserves a uniform buffer after a list has ended, whose programs are still set. It's refused, leaves its output as it
// was and asks no callback for memory, and the context goes on behind this list
static inline void reserve_after_list(int kind) {
    char *places[KIND_COUNT];
    record_in_own_memory(places);
    start_case(ENOUGH);
    // No uniform buffer starts at the context
    void *buffer = deferred;
    PRINT_REFUSED(reserve_buffer(kind, &buffer), "reserve %s uniforms after the list", kind_names[kind]);
    PRINT("the output stays as it was", buffer == deferred);
    print_no_calls();
    print_goes_on("after it", places);
    PRINT("destroy the context", sceGxmDestroyDeferredContext(deferred));
}

// The start of a list when the callback gives too little memory for commands or nothing. The context recorded a list
// before, and the commands memory that it got for that is taken away. The start fails. When there is memory again, the
// next start asks for it, and the list has its commands there and its uniforms behind the ones of the first list
static inline void begin_without_memory(answer wrong) {
    char *places[KIND_COUNT];
    record_in_callback_memory(places);
    set_needed("taken away", COMMANDS, NULL, 0);

    start_case(wrong);
    PRINT_REFUSED(sceGxmBeginCommandList(deferred), "begin: result");
    print_calls("begin", COMMANDS);

    start_case(PLENTY);
    PRINT_NEEDED(sceGxmBeginCommandList(deferred), "begin again: result");
    print_calls("begin again", COMMANDS);
    // Without new memory there is no place for the commands
    if (given[COMMANDS] == NULL)
        test_exit();
    places[COMMANDS] = given[COMMANDS];
    void *buffers[KIND_COUNT] = { NULL };
    PRINT_NEEDED(draw_and_end(buffers), "draw and end the list");
    print_list("list", buffers, places, places);
    PRINT("destroy the context", sceGxmDestroyDeferredContext(deferred));
}

// Records a list with two draws in a new context that has memory of its own, and does some calls between the draws. The
// second draw needs the programs and vertices that were set before these calls. Gives the uniform buffers of both draws
// and where the free memory starts after the list
static inline void record_two_draws(const char *name, void (*calls_between)(void), void *buffers[2][KIND_COUNT],
                                    char *places[KIND_COUNT]) {
    create_with_memory(KIND_BYTES, places);
    PRINT_NEEDED(sceGxmBeginCommandList(deferred), "%s: begin", name);
    PRINT_NEEDED(draw_with_uniforms(buffers[0]), "%s: draw", name);
    if (calls_between != NULL) {
        calls_between();
        print_no_calls();
    }
    PRINT_NEEDED(reserve_and_draw(buffers[1]), "%s: draw again", name);
    SceGxmCommandList list;
    PRINT_NEEDED(render_end_list(deferred, &list), "%s: end", name);

    // The second draw has its commands behind the ones of the first one
    char *from[KIND_COUNT] = { places[COMMANDS] + needed[COMMANDS], buffers[1][VERTEX], buffers[1][FRAGMENT] };
    for (int kind = VERTEX; kind < KIND_COUNT; kind++) {
        PRINTF((unsigned int)buffers[0][kind] == aligned(places[kind]), "%s: %s uniforms at the expected place", name,
               kind_names[kind]);
        PRINTF(is_behind(kind, buffers[1][kind], buffers[0][kind]), "%s: the ones of the second draw are behind them",
               name);
    }
    print_used(name, from, places);
    PRINTF(all_calls(), "%s: calls of the callbacks", name);
    PRINT_NEEDED(sceGxmDestroyDeferredContext(deferred), "destroy the context");
}

// Shows that a list goes on after calls that have to be refused while it's recorded. The same list without them comes
// first, in the same memory, so both have to use the same places. The calls print their results, and end the test when
// the list can't go on after one that works
static inline void refuse_between_draws(void (*calls_between)(void)) {
    void *buffers[2][2][KIND_COUNT] = { 0 };
    char *places[2][KIND_COUNT];
    record_two_draws("without refused calls", NULL, buffers[0], places[0]);
    record_two_draws("with refused calls", calls_between, buffers[1], places[1]);
    for (int kind = 0; kind < KIND_COUNT; kind++) {
        const int same = buffers[1][0][kind] == buffers[0][0][kind] && buffers[1][1][kind] == buffers[0][1][kind] &&
                         places[1][kind] == places[0][kind];
        PRINTF(same, "both used the same %s memory", kind_names[kind]);
    }
}

// Whether a list with a draw used the memory of this kind from this place on, with its uniform buffer there. Moves the
// place behind it
static inline int has_used(int kind, void *const buffers[KIND_COUNT], char **place) {
    char *const from = *place;
    void *next = deferred;
    if (get_memory(deferred, kind, &next) != 0)
        return 0;
    *place = next;
    return (kind == COMMANDS || (unsigned int)buffers[kind] == aligned(from)) && is_used(kind, from, next);
}

// Shows that a refused call left the size of the memory alone: lists with a draw go on at the free place of this kind
// until they used more than 1 KiB, which is more than such a call asks for, and never call its callback. The other
// kinds may get new memory
static inline void print_keeps_size(const char *name, int kind, char *place) {
    const unsigned int behind = (unsigned int)place + KIB + 4;
    start_case(PLENTY);
    int error = 0, right = 1;
    for (int i = 0; i < MAX_LISTS && right && (unsigned int)place < behind; i++) {
        void *buffers[KIND_COUNT] = { NULL };
        error = record_list(buffers);
        right = error == 0 && calls[kind] == 0 && has_used(kind, buffers, &place);
    }
    PRINTF(error, "%s: record more lists", name);
    PRINTF(calls[kind], "%s: calls of the %s callback", name, kind_names[kind]);
    PRINTF(right && (unsigned int)place >= behind, "%s: they used more than 1 KiB behind it", name);
}

// Destroys the context with the function for immediate ones. It's refused, and the context goes on
static inline void destroy_as_immediate(char *places[KIND_COUNT]) {
    start_case(ENOUGH);
    PRINT_REFUSED(sceGxmDestroyContext(deferred), "destroy it as an immediate one");
    print_no_calls();
    print_goes_on("after it", places);
    PRINT("destroy it", sceGxmDestroyDeferredContext(deferred));
}

// Gives the context wrong memory of one kind. It's refused, asks no callback for memory, and the context goes on in the
// memory that it has. The test ends at a wrong result, because the next list could write to memory that it can't use
static inline void set_wrong_memory(const char *name, int kind, char *mem, unsigned int size,
                                    char *places[KIND_COUNT]) {
    start_case(ENOUGH);
    PRINT_REFUSED(set_memory(deferred, kind, mem, size), "%s", name);
    print_no_calls();
    print_goes_on("after it", places);
    print_keeps_size("after this list", kind, places[kind]);
    PRINT("destroy the context", sceGxmDestroyDeferredContext(deferred));
}
