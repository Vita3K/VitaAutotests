// The references a shader patcher counts, the memory it reports, and what it does with programs that are in use. All of
// its memory comes from callbacks, which add up what they handed out for the patcher that their user data belongs to.
// Nothing is drawn. The programs are the shaders of the render tests. The test prints:
// - the count of a vertex program, a fragment program and the program that updates the mask, while they are made again
//   with the same arguments, referenced and released
// - whether the patcher reports the memory that the callbacks handed out, after each step
// - the user data, and whether the callbacks get the one that sceGxmShaderPatcherSetUserData sets
// - calls with the patcher of another program, and with NULL
// - a forced unregister of shaders whose programs are in use
// - an unregister and a destroy while programs are in use, and after they are released
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>
#include <stdlib.h>

#include "render.h"
#include "test.h"

// vitasdk has a stub for it but no prototype
int sceGxmShaderPatcherForceUnregisterProgram(SceGxmShaderPatcher *patcher, SceGxmShaderPatcherId id);

#define BLOCK_BYTES (64 * 1024)
#define ALLOCATIONS 64

enum { HOST, BUFFER, VERTEX_USSE, FRAGMENT_USSE, KINDS };

// The memory the callbacks handed out for one patcher, which gets a pointer to it as its user data
struct memory {
    struct {
        void *base;
        unsigned int size;
    } allocations[KINDS][ALLOCATIONS];
    unsigned int total[KINDS];
    int unknown_frees;
};
static struct memory first, first_moved, second;

// The blocks for the buffers and the code of the programs. Nothing in them is used again after a free.
static struct {
    char *base;
    unsigned int used, usse_offset;
} blocks[KINDS];

static char line[256];
static int length;

#define ADD(...) length += sceClibSnprintf(line + length, sizeof(line) - length, __VA_ARGS__)

static void end_line(void) {
    ADD("\n");
    test_output(line, length);
    length = 0;
}

static void *add_allocation(struct memory *memory, int kind, void *base, unsigned int size) {
    for (int i = 0; i < ALLOCATIONS; i++) {
        if (memory->allocations[kind][i].base == NULL) {
            memory->allocations[kind][i].base = base;
            memory->allocations[kind][i].size = size;
            memory->total[kind] += size;
            return base;
        }
    }
    return NULL;
}

static void remove_allocation(struct memory *memory, int kind, void *base) {
    for (int i = 0; i < ALLOCATIONS; i++) {
        if (base != NULL && memory->allocations[kind][i].base == base) {
            memory->total[kind] -= memory->allocations[kind][i].size;
            memory->allocations[kind][i].base = NULL;
            return;
        }
    }
    memory->unknown_frees++;
}

static void *block_alloc(struct memory *memory, int kind, unsigned int size) {
    char *base = blocks[kind].base + blocks[kind].used;
    blocks[kind].used += (size + 15) & ~15u;
    if (blocks[kind].used > BLOCK_BYTES)
        return NULL;
    return add_allocation(memory, kind, base, size);
}

static void *host_alloc(void *user_data, SceSize size) {
    return add_allocation(user_data, HOST, malloc(size), size);
}

static void host_free(void *user_data, void *base) {
    remove_allocation(user_data, HOST, base);
    free(base);
}

static void *buffer_alloc(void *user_data, SceSize size) {
    return block_alloc(user_data, BUFFER, size);
}

static void buffer_free(void *user_data, void *base) {
    remove_allocation(user_data, BUFFER, base);
}

static void *vertex_usse_alloc(void *user_data, SceSize size, unsigned int *usse_offset) {
    *usse_offset = blocks[VERTEX_USSE].usse_offset + blocks[VERTEX_USSE].used;
    return block_alloc(user_data, VERTEX_USSE, size);
}

static void vertex_usse_free(void *user_data, void *base) {
    remove_allocation(user_data, VERTEX_USSE, base);
}

static void *fragment_usse_alloc(void *user_data, SceSize size, unsigned int *usse_offset) {
    *usse_offset = blocks[FRAGMENT_USSE].usse_offset + blocks[FRAGMENT_USSE].used;
    return block_alloc(user_data, FRAGMENT_USSE, size);
}

static void fragment_usse_free(void *user_data, void *base) {
    remove_allocation(user_data, FRAGMENT_USSE, base);
}

static void allocate_block(int kind, const char *name) {
    const SceUID block = sceKernelAllocMemBlock(name, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, NULL);
    void *base = NULL;
    sceKernelGetMemBlockBase(block, &base);
    int result;
    if (kind == VERTEX_USSE)
        result = sceGxmMapVertexUsseMemory(base, BLOCK_BYTES, &blocks[kind].usse_offset);
    else if (kind == FRAGMENT_USSE)
        result = sceGxmMapFragmentUsseMemory(base, BLOCK_BYTES, &blocks[kind].usse_offset);
    else
        result = sceGxmMapMemory(base, BLOCK_BYTES, SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE);
    PRINTF(result, "map the memory for the %s", name);
    blocks[kind].base = base;
}

static SceGxmShaderPatcher *create_patcher(struct memory *memory, const char *name) {
    SceGxmShaderPatcherParams params = { 0 };
    params.userData = memory;
    params.hostAllocCallback = host_alloc;
    params.hostFreeCallback = host_free;
    params.bufferAllocCallback = buffer_alloc;
    params.bufferFreeCallback = buffer_free;
    params.vertexUsseAllocCallback = vertex_usse_alloc;
    params.vertexUsseFreeCallback = vertex_usse_free;
    params.fragmentUsseAllocCallback = fragment_usse_alloc;
    params.fragmentUsseFreeCallback = fragment_usse_free;
    SceGxmShaderPatcher *patcher = NULL;
    PRINTF(sceGxmShaderPatcherCreate(&params, &patcher), "create the %s patcher", name);
    return patcher;
}

// Whether the patcher reports what the callbacks handed out for it, and whether it uses as much as in before again
static void print_memory(const char *when, const SceGxmShaderPatcher *patcher, const struct memory *memory,
                         const unsigned int *before) {
    const unsigned int reported[KINDS] = {
        sceGxmShaderPatcherGetHostMemAllocated(patcher),
        sceGxmShaderPatcherGetBufferMemAllocated(patcher),
        sceGxmShaderPatcherGetVertexUsseMemAllocated(patcher),
        sceGxmShaderPatcherGetFragmentUsseMemAllocated(patcher),
    };
    ADD("%s: reported right", when);
    for (int i = 0; i < KINDS; i++)
        ADD(" %d", reported[i] == memory->total[i]);
    if (before != NULL) {
        ADD(", as much as before");
        for (int i = 0; i < KINDS; i++)
            ADD(" %d", memory->total[i] == before[i]);
    }
    end_line();
}

static void *create_vertex(SceGxmShaderPatcher *patcher, SceGxmShaderPatcherId id, int *result) {
    const SceGxmVertexAttribute attributes[2] = {
        { 0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3,
          sceGxmProgramParameterGetResourceIndex(sceGxmProgramFindParameterByName(color_v_gxp, "aPosition")) },
        { 0, 12, SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4,
          sceGxmProgramParameterGetResourceIndex(sceGxmProgramFindParameterByName(color_v_gxp, "aColor")) },
    };
    const SceGxmVertexStream stream = { 16, SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    SceGxmVertexProgram *program = NULL;
    *result = sceGxmShaderPatcherCreateVertexProgram(patcher, id, attributes, 2, &stream, 1, &program);
    return program;
}

static int add_vertex_reference(SceGxmShaderPatcher *patcher, void *program) {
    return sceGxmShaderPatcherAddRefVertexProgram(patcher, program);
}

static unsigned int vertex_references(SceGxmShaderPatcher *patcher, void *program) {
    unsigned int count = 0xFF;
    sceGxmShaderPatcherGetVertexProgramRefCount(patcher, program, &count);
    return count;
}

static int release_vertex(SceGxmShaderPatcher *patcher, void *program) {
    return sceGxmShaderPatcherReleaseVertexProgram(patcher, program);
}

static void *create_fragment(SceGxmShaderPatcher *patcher, SceGxmShaderPatcherId id, int *result) {
    SceGxmFragmentProgram *program = NULL;
    *result = sceGxmShaderPatcherCreateFragmentProgram(patcher, id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                       SCE_GXM_MULTISAMPLE_NONE, NULL, color_v_gxp, &program);
    return program;
}

static void *create_mask_update(SceGxmShaderPatcher *patcher, SceGxmShaderPatcherId id, int *result) {
    (void)id;
    SceGxmFragmentProgram *program = NULL;
    *result = sceGxmShaderPatcherCreateMaskUpdateFragmentProgram(patcher, &program);
    return program;
}

static int add_fragment_reference(SceGxmShaderPatcher *patcher, void *program) {
    return sceGxmShaderPatcherAddRefFragmentProgram(patcher, program);
}

static unsigned int fragment_references(SceGxmShaderPatcher *patcher, void *program) {
    unsigned int count = 0xFF;
    sceGxmShaderPatcherGetFragmentProgramRefCount(patcher, program, &count);
    return count;
}

static int release_fragment(SceGxmShaderPatcher *patcher, void *program) {
    return sceGxmShaderPatcherReleaseFragmentProgram(patcher, program);
}

static const struct program_kind {
    const char *name;
    void *(*create)(SceGxmShaderPatcher *patcher, SceGxmShaderPatcherId id, int *result);
    int (*add_reference)(SceGxmShaderPatcher *patcher, void *program);
    unsigned int (*references)(SceGxmShaderPatcher *patcher, void *program);
    int (*release)(SceGxmShaderPatcher *patcher, void *program);
} vertex_kind = { "vertex program", create_vertex, add_vertex_reference, vertex_references, release_vertex },
  fragment_kind = { "fragment program", create_fragment, add_fragment_reference, fragment_references,
                    release_fragment },
  mask_update_kind = { "mask update program", create_mask_update, add_fragment_reference, fragment_references,
                       release_fragment };

// Makes a program three times, adds a reference, and releases all of them. No call uses the program after the last
// release.
static void count_references(const struct program_kind *kind, SceGxmShaderPatcher *patcher, struct memory *memory,
                             SceGxmShaderPatcherId id) {
    unsigned int before[KINDS];
    sceClibMemcpy(before, memory->total, sizeof(before));
    void *made[3];
    ADD("%s made three times", kind->name);
    for (int i = 0; i < 3; i++) {
        int result;
        made[i] = kind->create(patcher, id, &result);
        ADD(", %X", (unsigned int)result);
        if (made[i] == NULL) {
            end_line();
            return;
        }
        ADD(" and %u references", kind->references(patcher, made[i]));
    }
    const int same = made[1] == made[0] && made[2] == made[0];
    ADD(", the same program %d", same);
    end_line();
    if (!same) {
        for (int i = 0; i < 3; i++)
            kind->release(patcher, made[i]);
        return;
    }
    print_memory("made", patcher, memory, NULL);
    ADD("%s, add a reference: %X", kind->name, (unsigned int)kind->add_reference(patcher, made[0]));
    ADD(" and %u references", kind->references(patcher, made[0]));
    end_line();
    ADD("%s, release it", kind->name);
    for (int left = 3; left >= 0; left--) {
        ADD(", %X", (unsigned int)kind->release(patcher, made[0]));
        if (left > 0)
            ADD(" and %u references", kind->references(patcher, made[0]));
    }
    end_line();
    print_memory("released", patcher, memory, before);
}

static void null_arguments(SceGxmShaderPatcher *patcher, SceGxmVertexProgram *vertex, SceGxmFragmentProgram *fragment,
                           SceGxmShaderPatcherId id) {
    unsigned int count;
    PRINT("add a vertex reference, NULL patcher", sceGxmShaderPatcherAddRefVertexProgram(NULL, vertex));
    PRINT("add a vertex reference, NULL program", sceGxmShaderPatcherAddRefVertexProgram(patcher, NULL));
    PRINT("add a fragment reference, NULL patcher", sceGxmShaderPatcherAddRefFragmentProgram(NULL, fragment));
    PRINT("add a fragment reference, NULL program", sceGxmShaderPatcherAddRefFragmentProgram(patcher, NULL));
    PRINT("count of a vertex program, NULL patcher",
          sceGxmShaderPatcherGetVertexProgramRefCount(NULL, vertex, &count));
    PRINT("count of a vertex program, NULL program",
          sceGxmShaderPatcherGetVertexProgramRefCount(patcher, NULL, &count));
    PRINT("count of a vertex program, NULL count", sceGxmShaderPatcherGetVertexProgramRefCount(patcher, vertex, NULL));
    PRINT("count of a fragment program, NULL patcher",
          sceGxmShaderPatcherGetFragmentProgramRefCount(NULL, fragment, &count));
    PRINT("count of a fragment program, NULL program",
          sceGxmShaderPatcherGetFragmentProgramRefCount(patcher, NULL, &count));
    PRINT("count of a fragment program, NULL count",
          sceGxmShaderPatcherGetFragmentProgramRefCount(patcher, fragment, NULL));
    PRINT("release a vertex program, NULL patcher", sceGxmShaderPatcherReleaseVertexProgram(NULL, vertex));
    PRINT("release a vertex program, NULL program", sceGxmShaderPatcherReleaseVertexProgram(patcher, NULL));
    PRINT("release a fragment program, NULL patcher", sceGxmShaderPatcherReleaseFragmentProgram(NULL, fragment));
    PRINT("release a fragment program, NULL program", sceGxmShaderPatcherReleaseFragmentProgram(patcher, NULL));
    PRINT("unregister, NULL patcher", sceGxmShaderPatcherUnregisterProgram(NULL, id));
    PRINT("unregister, NULL shader", sceGxmShaderPatcherUnregisterProgram(patcher, NULL));
    PRINT("forced unregister, NULL patcher", sceGxmShaderPatcherForceUnregisterProgram(NULL, id));
    PRINT("forced unregister, NULL shader", sceGxmShaderPatcherForceUnregisterProgram(patcher, NULL));
    PRINT("mask update program, NULL patcher", sceGxmShaderPatcherCreateMaskUpdateFragmentProgram(NULL, &fragment));
    PRINT("mask update program, NULL program", sceGxmShaderPatcherCreateMaskUpdateFragmentProgram(patcher, NULL));
    PRINT("destroy NULL", sceGxmShaderPatcherDestroy(NULL));
    PRINT("user data of NULL", sceGxmShaderPatcherGetUserData(NULL) != NULL);
    PRINT("set the user data of NULL", sceGxmShaderPatcherSetUserData(NULL, NULL));
    ADD("memory of NULL: %u %u %u %u", sceGxmShaderPatcherGetHostMemAllocated(NULL),
        sceGxmShaderPatcherGetBufferMemAllocated(NULL), sceGxmShaderPatcherGetVertexUsseMemAllocated(NULL),
        sceGxmShaderPatcherGetFragmentUsseMemAllocated(NULL));
    end_line();
}

// Calls of one patcher with programs and shaders of another
static void other_patcher(SceGxmShaderPatcher *owner, SceGxmShaderPatcher *other, SceGxmVertexProgram *vertex,
                          SceGxmFragmentProgram *fragment, SceGxmShaderPatcherId vertex_id,
                          SceGxmShaderPatcherId fragment_id) {
    unsigned int count;
    PRINT("other patcher, add a vertex reference", sceGxmShaderPatcherAddRefVertexProgram(other, vertex));
    PRINT("other patcher, count of a vertex program",
          sceGxmShaderPatcherGetVertexProgramRefCount(other, vertex, &count));
    PRINT("other patcher, release a vertex program", sceGxmShaderPatcherReleaseVertexProgram(other, vertex));
    PRINT("other patcher, add a fragment reference", sceGxmShaderPatcherAddRefFragmentProgram(other, fragment));
    PRINT("other patcher, count of a fragment program",
          sceGxmShaderPatcherGetFragmentProgramRefCount(other, fragment, &count));
    PRINT("other patcher, release a fragment program", sceGxmShaderPatcherReleaseFragmentProgram(other, fragment));
    ADD("references left: %u %u", vertex_references(owner, vertex), fragment_references(owner, fragment));
    end_line();
    int result;
    SceGxmVertexProgram *other_vertex = create_vertex(other, vertex_id, &result);
    PRINT("other patcher, make a vertex program", result);
    if (result == 0)
        sceGxmShaderPatcherReleaseVertexProgram(other, other_vertex);
    SceGxmFragmentProgram *other_fragment = create_fragment(other, fragment_id, &result);
    PRINT("other patcher, make a fragment program", result);
    if (result == 0)
        sceGxmShaderPatcherReleaseFragmentProgram(other, other_fragment);
}

static void display_callback(const void *callback_data) {
    (void)callback_data;
}

int main(void) {
    SceGxmInitializeParams init = { 0 };
    init.displayQueueMaxPendingCount = 2;
    init.displayQueueCallback = display_callback;
    init.displayQueueCallbackDataSize = 4;
    init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    PRINT("initialize libgxm", sceGxmInitialize(&init));
    allocate_block(BUFFER, "buffers");
    allocate_block(VERTEX_USSE, "vertex code");
    allocate_block(FRAGMENT_USSE, "fragment code");

    SceGxmShaderPatcher *patcher = create_patcher(&first, "first");
    if (patcher == NULL)
        test_exit();
    PRINT("its user data is right", sceGxmShaderPatcherGetUserData(patcher) == &first);
    print_memory("nothing made", patcher, &first, NULL);
    SceGxmShaderPatcherId vertex_id = NULL, fragment_id = NULL;
    PRINT("register the vertex shader", sceGxmShaderPatcherRegisterProgram(patcher, color_v_gxp, &vertex_id));
    PRINT("register the fragment shader", sceGxmShaderPatcherRegisterProgram(patcher, color_f_gxp, &fragment_id));
    PRINT("the shaders of the IDs are right", sceGxmShaderPatcherGetProgramFromId(vertex_id) == color_v_gxp &&
                                                  sceGxmShaderPatcherGetProgramFromId(fragment_id) == color_f_gxp);
    print_memory("shaders registered", patcher, &first, NULL);
    count_references(&vertex_kind, patcher, &first, vertex_id);
    count_references(&fragment_kind, patcher, &first, fragment_id);
    count_references(&mask_update_kind, patcher, &first, NULL);

    // From here on the callbacks have to count in the other struct
    first_moved = first;
    PRINT("set the user data", sceGxmShaderPatcherSetUserData(patcher, &first_moved));
    PRINT("its user data is right", sceGxmShaderPatcherGetUserData(patcher) == &first_moved);
    int results[2];
    SceGxmVertexProgram *vertex = create_vertex(patcher, vertex_id, &results[0]);
    SceGxmFragmentProgram *fragment = create_fragment(patcher, fragment_id, &results[1]);
    ADD("make a program of each: %X %X", (unsigned int)results[0], (unsigned int)results[1]);
    end_line();
    PRINT("the callbacks get it", first_moved.total[HOST] > first.total[HOST]);
    print_memory("programs made", patcher, &first_moved, NULL);

    SceGxmShaderPatcher *other = create_patcher(&second, "second");
    if (other == NULL || vertex == NULL || fragment == NULL)
        test_exit();
    other_patcher(patcher, other, vertex, fragment, vertex_id, fragment_id);
    null_arguments(patcher, vertex, fragment, vertex_id);
    ADD("references left: %u %u", vertex_references(patcher, vertex), fragment_references(patcher, fragment));
    end_line();

    // The second patcher, whose programs are never released
    SceGxmShaderPatcherId second_ids[3] = { NULL };
    PRINT("second patcher, register the vertex shader",
          sceGxmShaderPatcherRegisterProgram(other, color_v_gxp, &second_ids[0]));
    PRINT("second patcher, register the fragment shader",
          sceGxmShaderPatcherRegisterProgram(other, color_f_gxp, &second_ids[1]));
    PRINT("second patcher, register another shader",
          sceGxmShaderPatcherRegisterProgram(other, texture_f_gxp, &second_ids[2]));
    create_vertex(other, second_ids[0], &results[0]);
    create_fragment(other, second_ids[1], &results[1]);
    ADD("second patcher, make a program of each: %X %X", (unsigned int)results[0], (unsigned int)results[1]);
    end_line();
    PRINT("second patcher, forced unregister of the vertex shader",
          sceGxmShaderPatcherForceUnregisterProgram(other, second_ids[0]));
    PRINT("second patcher, forced unregister of the fragment shader",
          sceGxmShaderPatcherForceUnregisterProgram(other, second_ids[1]));
    print_memory("programs gone", other, &second, NULL);
    PRINT("destroy it with a shader registered", sceGxmShaderPatcherDestroy(other));
    ADD("second patcher, memory left: %u %u %u %u, wrong frees %d", second.total[HOST], second.total[BUFFER],
        second.total[VERTEX_USSE], second.total[FRAGMENT_USSE], second.unknown_frees);
    end_line();

    // The programs of the first patcher are still in use. When one of these calls works anyway, the calls after it
    // would use freed memory.
    int result = sceGxmShaderPatcherUnregisterProgram(patcher, vertex_id);
    PRINT("unregister the vertex shader while a program uses it", result);
    if (result == 0)
        test_exit();
    result = sceGxmShaderPatcherUnregisterProgram(patcher, fragment_id);
    PRINT("unregister the fragment shader while a program uses it", result);
    if (result == 0)
        test_exit();
    result = sceGxmShaderPatcherDestroy(patcher);
    PRINT("destroy the patcher while its programs are in use", result);
    if (result == 0)
        test_exit();
    ADD("references left: %u %u", vertex_references(patcher, vertex), fragment_references(patcher, fragment));
    end_line();
    PRINT("release the vertex program", sceGxmShaderPatcherReleaseVertexProgram(patcher, vertex));
    PRINT("release the fragment program", sceGxmShaderPatcherReleaseFragmentProgram(patcher, fragment));
    PRINT("unregister the vertex shader", sceGxmShaderPatcherUnregisterProgram(patcher, vertex_id));
    PRINT("unregister the fragment shader", sceGxmShaderPatcherUnregisterProgram(patcher, fragment_id));
    print_memory("shaders unregistered", patcher, &first_moved, NULL);
    PRINT("destroy the patcher", sceGxmShaderPatcherDestroy(patcher));
    ADD("first patcher, memory left: %u %u %u %u, wrong frees %d", first_moved.total[HOST], first_moved.total[BUFFER],
        first_moved.total[VERTEX_USSE], first_moved.total[FRAGMENT_USSE], first_moved.unknown_frees);
    end_line();
    test_exit();
    return 0;
}
