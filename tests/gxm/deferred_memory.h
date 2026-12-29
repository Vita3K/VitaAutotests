// A deferred context whose memory callbacks count their calls, and programs with default uniforms to draw with, for the
// tests about the memory of deferred contexts.
#pragma once

#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define KIB 0x400
#define CALLBACK_BYTES (1024 * KIB)
#define OWN_BYTES (128 * KIB)
#define LARGE_WORDS 2048

// The three kinds of memory of a deferred context
enum { COMMANDS, VERTEX, FRAGMENT, KIND_COUNT };

static const char *const kind_names[KIND_COUNT] = { "commands", "vertex", "fragment" };

// How a callback answers
typedef enum answer {
    ENOUGH,
    TOO_LITTLE,
    NONE,
    NOT_ALIGNED,
} answer;

static answer answers[KIND_COUNT];
static int calls[KIND_COUNT];
// What the last call was asked for, what the size was before it, and the memory it gave
static SceSize requests[KIND_COUNT], sizes_before[KIND_COUNT];
static char *given[KIND_COUNT];

static SceGxmContext *deferred;
// The memory that the callbacks give away, and memory for the test itself
static char *callback_memory, *own_memory;
static unsigned int callback_memory_used;
// Programs with 64 bytes and with 8 KiB of default uniforms, and one with 16 bytes
static SceGxmVertexProgram *small_vertex, *large_vertex;
static SceGxmFragmentProgram *fragment;
static float *vertices;
static unsigned short *indices;

static void *give(int kind, SceSize requested, SceSize *size) {
    calls[kind]++;
    requests[kind] = requested;
    sizes_before[kind] = *size;
    if (answers[kind] == NONE || callback_memory_used + requested + 16 > CALLBACK_BYTES)
        return NULL;
    given[kind] = callback_memory + callback_memory_used;
    callback_memory_used += (requested + 16 + 15) & ~15u;
    *size = answers[kind] == TOO_LITTLE ? requested - 4 : requested;
    return given[kind] + (answers[kind] == NOT_ALIGNED ? 2 : 0);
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
    attributes[0].regIndex = sceGxmProgramParameterGetResourceIndex(position);
    attributes[1].regIndex = sceGxmProgramParameterGetResourceIndex(color);
    const SceGxmVertexStream stream = { sizeof(render_color_vertex), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    return render_vertex_program_from(program, attributes, 2, &stream, 1, error);
}

static void set_up_memory_and_programs(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    callback_memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                            CALLBACK_BYTES + OWN_BYTES + 4 * KIB, &error);
    PRINT("allocate the memory", error);
    if (callback_memory == NULL)
        test_exit();
    own_memory = callback_memory + CALLBACK_BYTES;
    vertices = (float *)(own_memory + OWN_BYTES);
    indices = (unsigned short *)(own_memory + OWN_BYTES + KIB);
    sceClibMemset(callback_memory, 0, CALLBACK_BYTES + OWN_BYTES + 4 * KIB);

    small_vertex = make_vertex_program(color_v_gxp, &error);
    PRINT("make the vertex program", error);
    // A copy of the program that asks for more default uniforms than it uses
    static unsigned int large_program_data[2 * KIB / 4];
    sceClibMemcpy(large_program_data, color_v_gxp, sceGxmProgramGetSize(color_v_gxp));
    large_program_data[0x64 / 4] = LARGE_WORDS;
    const SceGxmProgram *const large = (const SceGxmProgram *)large_program_data;
    large_vertex = make_vertex_program(large, &error);
    PRINT("make the large vertex program", error);
    fragment = render_program_from(clear_f_gxp, color_v_gxp, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                   SCE_GXM_MULTISAMPLE_NONE, &error);
    PRINT("make the fragment program", error);
    PRINT("default uniforms of the vertex program", sceGxmProgramGetDefaultUniformBufferSize(color_v_gxp));
    PRINT("default uniforms of the large vertex program", sceGxmProgramGetDefaultUniformBufferSize(large));
    PRINT("default uniforms of the fragment program", sceGxmProgramGetDefaultUniformBufferSize(clear_f_gxp));
    if (small_vertex == NULL || large_vertex == NULL || fragment == NULL)
        test_exit();
}

static int draw(void) {
    return sceGxmDraw(deferred, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, 3);
}
