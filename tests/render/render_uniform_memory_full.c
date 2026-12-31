// What draws show when their default uniform buffers don't fit into the memory of the context all at once. An app gives
// an immediate context memory for the default uniform buffers of the vertex and of the fragment programs, and it may be
// much smaller than what a scene needs. The reserve functions then wait until the GPU has read old buffers, so each
// draw still gets its own values.
//
// Each case draws the 4096 cells of cell_draws.h, which need 256 KiB and 64 KiB of uniforms, and counts the ones that
// were drawn and the ones with the right color. The host memory of the contexts is also in memory that the GPU maps.
// - "enough memory": a context with 512 KiB for each stage
// - "one scene": a context with 32 KiB for each stage, all draws in one scene
// - "16 scenes": the same with 256 draws in each scene, without waiting in between
// - "uneven memory": a context with 32 KiB and 4 bytes for each stage, all draws in one scene
#include "cell_draws.h"

enum { ENOUGH, LITTLE, UNEVEN, CONTEXTS };

// Between two memories, so that the end of one isn't the start of the next one
#define GAP_BYTES 64

static struct {
    SceGxmContext *context;
    cell_memory memory[CELL_STAGES];
} contexts[CONTEXTS];

static void create_context(const char *name, int which, SceSize uniform_bytes) {
    const SceSize room = (uniform_bytes + GAP_BYTES + 15) & ~15;
    const SceSize rings_bytes = SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE + 2 * room;
    int error = 0;
    char *const memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                               rings_bytes + SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE, &error);
    PRINT_NEEDED(error, "%s: allocate the memory", name);
    SceGxmContextParams params = { 0 };
    params.hostMem = memory + rings_bytes;
    params.hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE;
    params.vdmRingBufferMem = memory;
    params.vdmRingBufferMemSize = SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE;
    params.vertexRingBufferMem = memory + SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE;
    params.vertexRingBufferMemSize = uniform_bytes;
    params.fragmentRingBufferMem = memory + SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE + room;
    params.fragmentRingBufferMemSize = uniform_bytes;
    contexts[which].memory[CELL_VERTEX] = (cell_memory){ params.vertexRingBufferMem, uniform_bytes };
    contexts[which].memory[CELL_FRAGMENT] = (cell_memory){ params.fragmentRingBufferMem, uniform_bytes };

    const SceUID block = sceKernelAllocMemBlock("fragment USSE ring", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE, NULL);
    PRINT_NEEDED(block < 0 ? block : 0, "%s: allocate the memory for USSE code", name);
    PRINT_NEEDED(sceKernelGetMemBlockBase(block, &params.fragmentUsseRingBufferMem), "%s: get its address", name);
    params.fragmentUsseRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE;
    PRINT_NEEDED(sceGxmMapFragmentUsseMemory(params.fragmentUsseRingBufferMem, params.fragmentUsseRingBufferMemSize,
                                             &params.fragmentUsseRingBufferOffset),
                 "%s: map it", name);
    const int created = sceGxmCreateContext(&params, &contexts[which].context);
    PRINT_NEEDED(created == 0 && contexts[which].context == NULL ? -1 : created, "%s: create the context", name);
}

static void draw_all(const char *name, int which, int scenes) {
    SceGxmContext *const context = contexts[which].context;
    const int draws = CELLS * CELLS / scenes;
    clear_cells();
    int error = 0;
    for (int scene = 0; scene < scenes && error == 0; scene++) {
        error = begin_cell_scene(context);
        if (error != 0)
            break;
        error = set_cell_state(context);
        for (int i = scene * draws; i < (scene + 1) * draws && error == 0; i++)
            error = draw_cell(context, contexts[which].memory, 0, i % CELLS, i / CELLS);
        end_cell_scene(name, context, error);
    }
    sceGxmFinish(context);
    print_cells(name, 0, error);
}

int main(void) {
    set_up_cells();
    create_context("enough memory", ENOUGH, 512 * KIB);
    create_context("little memory", LITTLE, 32 * KIB);
    create_context("uneven memory", UNEVEN, 32 * KIB + 4);
    draw_all("enough memory", ENOUGH, 1);
    draw_all("one scene", LITTLE, 1);
    draw_all("16 scenes", LITTLE, 16);
    draw_all("uneven memory", UNEVEN, 1);
    render_draw_into(NULL);
    for (int i = 0; i < CONTEXTS; i++)
        PRINTF(sceGxmDestroyContext(contexts[i].context), "destroy context %d", i + 1);
    test_exit();
    return 0;
}
