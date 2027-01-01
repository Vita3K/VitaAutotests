// What draws return while precomputed states are set that were made for other programs.
//
// A draw is only refused here when a program has default uniforms and its stage has no precomputed state, because this
// test reserves no uniforms. Recording a draw returns the same for a state, or a precomputed draw, of another program,
// also when only one of the two programs has default uniforms or a texture, or when the precomputed draw has fewer
// vertex streams than the program that is set. That says nothing about what the GPU would do with it. No scene executes
// the lists, because it would read uniforms, textures and vertices that are not there.
//
// Each stage has a program and a precomputed state. A is the program without default uniforms, or its state, and B the
// one with them. That makes 36 situations, and a line for each way to draw has what it returns in them:
//   draw                   sceGxmDraw
//   instanced              sceGxmDrawInstanced with two instances
//   precomputed            sceGxmDrawPrecomputed with the draw of the vertex program that is set
//   precomputed instanced  the same with two instances
//   other                  sceGxmDrawPrecomputed with the draw of the other vertex program
//   other instanced        the same with two instances
//
// Then every sequence of three calls is recorded in every situation, with all setters and all ways to draw, and with
// each way to draw twice in a row after it. Each draw has to return what its line has for the settings at that moment.
// So a setter must change its own setting only, at once and until it's set again, and a draw must change none of them,
// also when it's refused. Three calls are any call and the two that it takes to make the draws at the end depend on one
// setting only. With four calls, the test would take 16 times as long.
// Draws return the same with the states A and B, so they show whether a stage has a state, but not which one it is.
// The first draws that return something else are printed with the situation, the calls and the number of their
// sequence, and with what they have to return. Sequences with successive numbers share a list, and all of them are
// printed when it doesn't end.
//
// The characters of a line are for the situations. The four blocks have the programs A A, A B, B A and B B, the vertex
// program first. The three groups of a block have no vertex state, A and B, and the three characters of a group have no
// fragment state, A and B.
//   o  0
//   -  0x805B0011, a stage has a program with default uniforms, but no precomputed state and no reserved buffer
//   ?  anything else, which is printed before the line

// The memory of a list for each kind, 6 KiB for each of up to 40 draws, so that larger commands fit too. No scene
// executes the lists, so all of them can have the same memory
#define LIST_RING (256 * 1024u)
#define LIST_PLACES 1
#include "command_lists.h"

#define NOT_RESERVED 0x805B0011u
#define STREAMS 2
#define SITUATIONS 36
// The calls of a sequence, the draw comes last and is repeated
#define SEQUENCE_CALLS 4
// The sequences of a list, which starts at a multiple of this number
#define LIST_SEQUENCES 8
// Each line takes 2 ms, so not all are printed when every draw returns something else
#define PRINTED_DRAWS 32

// The vertex programs are clear_v, which has one vertex stream, and texture_v, which has two. The fragment programs are
// texture_f, which has a texture, and clear_f. texture_f also reads texture coordinates, which clear_v doesn't write.
// The draws of these two without any state are the control for that: they return 0, so the pair alone refuses nothing
enum { NONE, A, B, VALUES };
enum { VERTEX_PROGRAM, FRAGMENT_PROGRAM, VERTEX_STATE, FRAGMENT_STATE, SETTINGS };
enum { INDEXED, INSTANCED, PRECOMPUTED, PRECOMPUTED_INSTANCED, OTHER, OTHER_INSTANCED, WAYS };

static const struct {
    const char *name;
    int setting, value;
} calls[] = {
    // The number of a call that draws is also the way to draw
    [INDEXED] = { .name = "draw" },
    [INSTANCED] = { .name = "instanced" },
    [PRECOMPUTED] = { .name = "precomputed" },
    [PRECOMPUTED_INSTANCED] = { .name = "precomputed instanced" },
    [OTHER] = { .name = "other" },
    [OTHER_INSTANCED] = { .name = "other instanced" },
    { "vertex program A", VERTEX_PROGRAM, A },
    { "vertex program B", VERTEX_PROGRAM, B },
    { "fragment program A", FRAGMENT_PROGRAM, A },
    { "fragment program B", FRAGMENT_PROGRAM, B },
    { "vertex state NULL", VERTEX_STATE, NONE },
    { "vertex state A", VERTEX_STATE, A },
    { "vertex state B", VERTEX_STATE, B },
    { "fragment state NULL", FRAGMENT_STATE, NONE },
    { "fragment state A", FRAGMENT_STATE, A },
    { "fragment state B", FRAGMENT_STATE, B },
};
#define CALLS ((int)(sizeof(calls) / sizeof(calls[0])))

// These return an error too, which the header doesn't declare
static int (*const set_vertex_uniforms)(SceGxmPrecomputedVertexState *, void *) =
    (void *)sceGxmPrecomputedVertexStateSetDefaultUniformBuffer;
static int (*const set_fragment_uniforms)(SceGxmPrecomputedFragmentState *, void *) =
    (void *)sceGxmPrecomputedFragmentStateSetDefaultUniformBuffer;
static int (*const set_parameters)(SceGxmPrecomputedDraw *, SceGxmPrimitiveType, SceGxmIndexFormat, const void *,
                                   unsigned int) = (void *)sceGxmPrecomputedDrawSetParams;
static int (*const set_instanced_parameters)(SceGxmPrecomputedDraw *, SceGxmPrimitiveType, SceGxmIndexFormat,
                                             const void *, unsigned int, unsigned int) =
    (void *)sceGxmPrecomputedDrawSetParamsInstanced;

static SceGxmContext *recorder;
// The ones of NONE stay empty
static SceGxmVertexProgram *vertex_programs[VALUES];
static SceGxmFragmentProgram *fragment_programs[VALUES];
static SceGxmPrecomputedVertexState vertex_states[VALUES];
static SceGxmPrecomputedFragmentState fragment_states[VALUES];
static SceGxmPrecomputedDraw draws[VALUES], instanced_draws[VALUES];
static SceGxmTexture texture;
static const void *vertex_streams[STREAMS];
// The sequence that is recorded, with its number and the settings at its start and at the moment
static struct {
    int number;
    int start[SETTINGS], settings[SETTINGS];
    int calls[SEQUENCE_CALLS], call_count;
} now;
// What each way to draw returns in each situation
static int returned[WAYS][SITUATIONS];
// The draws of the sequences, how many were refused, and how many returned something else than in the lines
static int drawn, refused, others;

// Memory for a state or a draw, which may need none
static void *get_memory(const char *name, unsigned int size) {
    void *const memory = render_texture_memory(size + 16);
    list_step(name, memory == NULL ? -1 : 0);
    return memory;
}

// Makes a program from a copy of the shader, because the helpers have registered the shader itself already. Its
// attributes have as many components as in the program of the helpers, but each has a stream of its own
static SceGxmVertexProgram *make_vertex_program(const SceGxmProgram *gxp, unsigned int size, const int components[],
                                                int count) {
    static const char *const names[STREAMS] = { "aPosition", "aTexcoord" };
    SceGxmProgram *const shader = malloc(size);
    list_step("copy a vertex shader", shader == NULL ? -1 : 0);
    sceClibMemcpy(shader, gxp, size);
    SceGxmVertexAttribute attributes[STREAMS];
    SceGxmVertexStream streams[STREAMS];
    for (int i = 0; i < count; i++) {
        const SceGxmProgramParameter *const parameter = sceGxmProgramFindParameterByName(shader, names[i]);
        list_step("find an attribute", parameter == NULL ? -1 : 0);
        attributes[i] = (SceGxmVertexAttribute){ i, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, components[i],
                                                 sceGxmProgramParameterGetResourceIndex(parameter) };
        streams[i] = (SceGxmVertexStream){ sizeof(render_texture_vertex), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    }
    int error;
    SceGxmVertexProgram *const program
        = render_vertex_program_from(shader, attributes, count, streams, count, &error);
    list_step("make its program", error);
    return program;
}

static void make_programs(void) {
    vertex_programs[B] = make_vertex_program(texture_v_gxp, texture_v_gxp_size, (const int[]){ 3, 2 }, STREAMS);
    vertex_programs[A] = make_vertex_program(clear_v_gxp, clear_v_gxp_size, (const int[]){ 2 }, 1);
    fragment_programs[B] = lists.fragment_program;
    int error;
    fragment_programs[A] = render_texture_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, &error);
    list_step("make a fragment program with a texture", error);
    const int only_these = sceGxmProgramGetDefaultUniformBufferSize(texture_v_gxp) != 0
                           && sceGxmProgramGetDefaultUniformBufferSize(clear_v_gxp) == 0
                           && sceGxmProgramGetDefaultUniformBufferSize(clear_f_gxp) != 0
                           && sceGxmProgramGetDefaultUniformBufferSize(texture_f_gxp) == 0;
    PRINT("only texture_v and clear_f have default uniforms", only_these);
    if (!only_these)
        test_exit();
}

static void make_draw(SceGxmPrecomputedDraw *draw, const SceGxmVertexProgram *program) {
    void *const memory = get_memory("allocate a draw", sceGxmGetPrecomputedDrawSize(program));
    list_step("make it", sceGxmPrecomputedDrawInit(draw, program, memory));
    list_step("set its vertices", sceGxmPrecomputedDrawSetAllVertexStreams(draw, vertex_streams));
}

// Each state has everything that its own program needs
static void make_states(void) {
    vertex_streams[0] = lists.vertices;
    vertex_streams[1] = &lists.vertices->u;
    void *const uniforms = get_memory("allocate the uniforms", 64);
    void *const pixels = get_memory("allocate the texture", 8 * 8 * 4);
    list_step("make the texture", sceGxmTextureInitLinear(&texture, pixels, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, 8, 8, 1));
    for (int i = A; i <= B; i++) {
        void *memory = get_memory("allocate a vertex state", sceGxmGetPrecomputedVertexStateSize(vertex_programs[i]));
        list_step("make it", sceGxmPrecomputedVertexStateInit(&vertex_states[i], vertex_programs[i], memory));
        memory = get_memory("allocate a fragment state", sceGxmGetPrecomputedFragmentStateSize(fragment_programs[i]));
        list_step("make it", sceGxmPrecomputedFragmentStateInit(&fragment_states[i], fragment_programs[i], memory));
        make_draw(&draws[i], vertex_programs[i]);
        list_step("set its parameters", set_parameters(&draws[i], SCE_GXM_PRIMITIVE_TRIANGLE_STRIP,
                                                       SCE_GXM_INDEX_FORMAT_U16, lists.indices, 4));
        make_draw(&instanced_draws[i], vertex_programs[i]);
        list_step("set its parameters", set_instanced_parameters(&instanced_draws[i], SCE_GXM_PRIMITIVE_TRIANGLE_STRIP,
                                                                 SCE_GXM_INDEX_FORMAT_U16, lists.indices, 8, 4));
    }
    list_step("set the vertex uniforms", set_vertex_uniforms(&vertex_states[B], uniforms));
    const void *read = sceGxmPrecomputedVertexStateGetDefaultUniformBuffer(&vertex_states[B]);
    list_step("read them back", read == uniforms ? 0 : -1);
    list_step("set the fragment uniforms", set_fragment_uniforms(&fragment_states[B], uniforms));
    read = sceGxmPrecomputedFragmentStateGetDefaultUniformBuffer(&fragment_states[B]);
    list_step("read them back", read == uniforms ? 0 : -1);
    list_step("set the texture", sceGxmPrecomputedFragmentStateSetTexture(&fragment_states[A], 0, &texture));
}

// The settings at the start of the sequence, in the order of their numbers, and its calls
static const char *describe_sequence(void) {
    static const char *const names[VALUES] = { "NULL", "A", "B" };
    static char text[128];
    int length = sceClibSnprintf(text, sizeof(text), "%s %s %s %s", names[now.start[VERTEX_PROGRAM]],
                                 names[now.start[FRAGMENT_PROGRAM]], names[now.start[VERTEX_STATE]],
                                 names[now.start[FRAGMENT_STATE]]);
    for (int i = 0; i < now.call_count; i++)
        length += sceClibSnprintf(text + length, sizeof(text) - length, ", %s", calls[now.calls[i]].name);
    return text;
}

// Ends the test when a call fails that every list needs
static void needed(const char *what, int error) {
    if (error == 0)
        return;
    PRINTF(error, "%s, %s", describe_sequence(), what);
    test_exit();
}

static void set(int setting, int value) {
    now.settings[setting] = value;
    if (setting == VERTEX_PROGRAM)
        sceGxmSetVertexProgram(recorder, vertex_programs[value]);
    else if (setting == FRAGMENT_PROGRAM)
        sceGxmSetFragmentProgram(recorder, fragment_programs[value]);
    else if (setting == VERTEX_STATE)
        sceGxmSetPrecomputedVertexState(recorder, value == NONE ? NULL : &vertex_states[value]);
    else
        sceGxmSetPrecomputedFragmentState(recorder, value == NONE ? NULL : &fragment_states[value]);
}

static int draw(int way) {
    const int program = now.settings[VERTEX_PROGRAM], other = A + B - program;
    if (way == INDEXED)
        return sceGxmDraw(recorder, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, lists.indices, 4);
    if (way == INSTANCED) // Draws the same four indices twice
        return sceGxmDrawInstanced(recorder, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, lists.indices,
                                   8, 4);
    if (way == PRECOMPUTED || way == OTHER)
        return sceGxmDrawPrecomputed(recorder, &draws[way == PRECOMPUTED ? program : other]);
    return sceGxmDrawPrecomputed(recorder, &instanced_draws[way == PRECOMPUTED_INSTANCED ? program : other]);
}

static void begin_list(void) {
    needed("set the memory", set_list_memory(recorder, 0));
    needed("begin the list", sceGxmBeginCommandList(recorder));
    set_list_state(recorder);
    for (int i = 0; i < STREAMS; i++)
        needed("set the vertices", sceGxmSetVertexStream(recorder, i, vertex_streams[i]));
    needed("set the texture", sceGxmSetFragmentTexture(recorder, 0, &texture));
}

// Chooses the situation in which the next sequence starts
static void choose_start(int situation) {
    now.start[VERTEX_PROGRAM] = situation < SITUATIONS / 2 ? A : B;
    now.start[FRAGMENT_PROGRAM] = situation / (VALUES * VALUES) % 2 == 0 ? A : B;
    now.start[VERTEX_STATE] = situation / VALUES % VALUES;
    now.start[FRAGMENT_STATE] = situation % VALUES;
}

static void set_start(void) {
    // The sequence before may have left states set
    set(VERTEX_STATE, NONE);
    set(FRAGMENT_STATE, NONE);
    for (int i = 0; i < SETTINGS; i++)
        set(i, now.start[i]);
}

static int end_list(void) {
    SceGxmCommandList list;
    return render_end_list(recorder, &list);
}

// The situation at the moment
static int get_situation(void) {
    const int programs = (now.settings[VERTEX_PROGRAM] - A) * 2 + now.settings[FRAGMENT_PROGRAM] - A;
    return (programs * VALUES + now.settings[VERTEX_STATE]) * VALUES + now.settings[FRAGMENT_STATE];
}

static void print_line(const char *name, const int statuses[SITUATIONS]) {
    char line[2 * SITUATIONS];
    int length = 0;
    for (int i = 0; i < SITUATIONS; i++) {
        if (i != 0 && i % (VALUES * VALUES) == 0)
            line[length++] = ' ';
        if (i != 0 && i % VALUES == 0)
            line[length++] = ' ';
        line[length++] = statuses[i] == 0 ? 'o' : (unsigned int)statuses[i] == NOT_RESERVED ? '-' : '?';
    }
    line[length] = '\0';
    char output[160];
    length = sceClibSnprintf(output, sizeof(output), "%s: %s\n", name, line);
    test_output(output, length);
}

static void draw_in_situations(int way) {
    now.calls[0] = way;
    now.call_count = 1;
    for (int i = 0; i < SITUATIONS; i++) {
        choose_start(i);
        begin_list();
        set_start();
        returned[way][i] = draw(way);
        if (returned[way][i] != 0 && (unsigned int)returned[way][i] != NOT_RESERVED)
            PRINTF(returned[way][i], "%s", describe_sequence());
        needed("end the list", end_list());
    }
    print_line(calls[way].name, returned[way]);
}

// Records a draw, which has to return the same as in its line
static void check_draw(int way, int number) {
    const int status = draw(way), expected = returned[way][get_situation()];
    drawn++;
    refused += status != 0;
    if (status == expected || others++ >= PRINTED_DRAWS)
        return;
    char output[192];
    const int length = sceClibSnprintf(output, sizeof(output), "%s, call %d of sequence %d: 0x%08X, expected 0x%08X\n",
                                       describe_sequence(), number, now.number, (unsigned int)status,
                                       (unsigned int)expected);
    test_output(output, length);
}

// Records a sequence of calls and repeats the draw at its end
static void record_sequence(void) {
    set_start();
    for (int i = 0; i < SEQUENCE_CALLS; i++) {
        const int call = now.calls[i];
        if (call < WAYS)
            check_draw(call, i + 1);
        else
            set(calls[call].setting, calls[call].value);
    }
    check_draw(now.calls[SEQUENCE_CALLS - 1], SEQUENCE_CALLS + 1);
}

// Chooses the sequence with this number, whose digits are the calls before the draw, the situation and the way to draw
static void choose_sequence(int number) {
    now.number = number;
    for (int i = SEQUENCE_CALLS - 2; i >= 0; i--) {
        now.calls[i] = number % CALLS;
        number /= CALLS;
    }
    now.calls[SEQUENCE_CALLS - 1] = number / SITUATIONS;
    now.call_count = SEQUENCE_CALLS;
    choose_start(number % SITUATIONS);
}

static void record_sequences(void) {
    int count = WAYS * SITUATIONS;
    for (int i = 0; i < SEQUENCE_CALLS - 1; i++)
        count *= CALLS;
    for (int first = 0; first < count; first += LIST_SEQUENCES) {
        const int end = first + LIST_SEQUENCES < count ? first + LIST_SEQUENCES : count;
        choose_sequence(first);
        begin_list();
        for (int i = first; i < end; i++) {
            choose_sequence(i);
            record_sequence();
        }
        const int error = end_list();
        if (error == 0)
            continue;
        // Each of its sequences can be the reason
        for (int i = first; i < end; i++) {
            choose_sequence(i);
            PRINTF(error, "%s, end the list", describe_sequence());
        }
        test_exit();
    }
    PRINT("draws in sequences", drawn);
    PRINT("refused draws", refused);
    PRINT("draws that returned something else than in the lines", others);
}

int main(void) {
    static char host_memory[SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE] __attribute__((aligned(16)));
    set_up_lists();
    list_step("create a deferred context", create_list_context(host_memory, &recorder));
    make_programs();
    make_states();
    for (int i = 0; i < WAYS; i++)
        draw_in_situations(i);
    record_sequences();
    test_exit();
    return 0;
}
