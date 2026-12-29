// What draws show when their default uniform buffers don't fit into the memory of the context all at once. An app gives
// an immediate context memory for the default uniform buffers of the vertex and of the fragment programs, and it may be
// much smaller than what a scene needs. The reserve functions then wait until the GPU has read old buffers, so each
// draw still gets its own values.
//
// 4096 draws fill a surface with cells of 4 by 4 pixels. All draws have the same vertices, their place comes from the
// default uniform buffer of the vertex program (64 bytes) and their color from the one of the fragment program (16
// bytes). For each case the test counts the cells where all pixels were drawn, and the ones with the right color.
// - "enough memory": the context of the helpers, which has 2 MiB and 512 KiB, for the 256 KiB and 64 KiB of the draws
// - "one scene": a context with 32 KiB for each, all draws in one scene
// - "16 scenes": the same with 256 draws in each scene, without waiting in between
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define KIB 0x400
#define SMALL_BYTES (32 * KIB)
#define CELLS 64
#define CELL_SIZE 4
#define SIZE (CELLS * CELL_SIZE)
#define BACKGROUND 0x11223344u

static SceGxmContext *small_context;
static SceGxmRenderTarget *target;
static SceGxmColorSurface surface;
static unsigned int *pixels;
static SceGxmVertexProgram *vertex_program;
static SceGxmFragmentProgram *fragment_program;
static const SceGxmProgramParameter *place_param, *color_param;
static render_color_vertex *vertices;
static unsigned short *indices;

static unsigned int cell_color(int column, int row) {
    return 0xFF000000 | ((column ^ row) + 1) << 16 | (row * 4) << 8 | (column * 4);
}

static int create_small_context(void) {
    static char host_memory[SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE] __attribute__((aligned(16)));
    int error = 0;
    char *const rings = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                              SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE + 2 * SMALL_BYTES, &error);
    if (rings == NULL)
        return error;
    SceGxmContextParams params = { 0 };
    params.hostMem = host_memory;
    params.hostMemSize = sizeof(host_memory);
    params.vdmRingBufferMem = rings;
    params.vdmRingBufferMemSize = SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE;
    params.vertexRingBufferMem = rings + SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE;
    params.vertexRingBufferMemSize = SMALL_BYTES;
    params.fragmentRingBufferMem = rings + SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE + SMALL_BYTES;
    params.fragmentRingBufferMemSize = SMALL_BYTES;

    const SceUID block = sceKernelAllocMemBlock("fragment USSE ring", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                                SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE, NULL);
    if (block < 0)
        return block;
    error = sceKernelGetMemBlockBase(block, &params.fragmentUsseRingBufferMem);
    if (error < 0)
        return error;
    params.fragmentUsseRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE;
    error = sceGxmMapFragmentUsseMemory(params.fragmentUsseRingBufferMem, params.fragmentUsseRingBufferMemSize,
                                        &params.fragmentUsseRingBufferOffset);
    return error < 0 ? error : sceGxmCreateContext(&params, &small_context);
}

static void set_up(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    char *const memory =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SIZE * SIZE * 4 + 4 * KIB, &error);
    PRINT("allocate the surface", error);
    if (memory == NULL)
        test_exit();
    pixels = (unsigned int *)memory;
    vertices = (render_color_vertex *)(memory + SIZE * SIZE * 4);
    indices = (unsigned short *)(memory + SIZE * SIZE * 4 + KIB);
    for (int i = 0; i < 4; i++) {
        vertices[i] = (render_color_vertex){ i & 1, i >> 1, 0.5f, 0xFFFFFFFF };
        indices[i] = i;
    }

    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    const int initialized =
        sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                               SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE,
                               pixels);
    PRINT("init the color surface", initialized);

    SceGxmVertexAttribute attributes[2] = {
        { .streamIndex = 0, .offset = 0, .format = SCE_GXM_ATTRIBUTE_FORMAT_F32, .componentCount = 3 },
        { .streamIndex = 0, .offset = 12, .format = SCE_GXM_ATTRIBUTE_FORMAT_U8N, .componentCount = 4 },
    };
    const SceGxmProgramParameter *const position = sceGxmProgramFindParameterByName(color_v_gxp, "aPosition");
    const SceGxmProgramParameter *const color = sceGxmProgramFindParameterByName(color_v_gxp, "aColor");
    attributes[0].regIndex = sceGxmProgramParameterGetResourceIndex(position);
    attributes[1].regIndex = sceGxmProgramParameterGetResourceIndex(color);
    const SceGxmVertexStream stream = { sizeof(render_color_vertex), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    vertex_program = render_vertex_program_from(color_v_gxp, attributes, 2, &stream, 1, &error);
    PRINT("make the vertex program", error);
    fragment_program = render_program_from(clear_f_gxp, color_v_gxp, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                           SCE_GXM_MULTISAMPLE_NONE, &error);
    PRINT("make the fragment program", error);
    place_param = sceGxmProgramFindParameterByName(color_v_gxp, "wvp");
    color_param = sceGxmProgramFindParameterByName(clear_f_gxp, "uClearColor");
    PRINT("find the uniforms", place_param != NULL && color_param != NULL);

    error = create_small_context();
    PRINT("create a context with little memory", error);
    if (created < 0 || initialized < 0 || vertex_program == NULL || fragment_program == NULL || place_param == NULL
        || color_param == NULL || error < 0)
        test_exit();
}

// Draws the unit square to a cell of the surface
static int draw_cell(SceGxmContext *context, int column, int row) {
    void *buffer = NULL;
    int error = sceGxmReserveVertexDefaultUniformBuffer(context, &buffer);
    if (error < 0)
        return error;
    // A row vector is multiplied with it. Row 0 of the surface is at the top, where y is 1
    const float step = 2.0f / CELLS;
    const float place[16] = {
        step, 0, 0, 0, 0, -step, 0, 0, 0, 0, 1, 0, column * step - 1.0f, 1.0f - row * step, 0, 1,
    };
    error = sceGxmSetUniformDataF(buffer, place_param, 0, 16, place);
    if (error < 0)
        return error;
    error = sceGxmReserveFragmentDefaultUniformBuffer(context, &buffer);
    if (error < 0)
        return error;
    const unsigned int color = cell_color(column, row);
    const float values[4] = { (color & 0xFF) / 255.0f, (color >> 8 & 0xFF) / 255.0f, (color >> 16 & 0xFF) / 255.0f,
                              1.0f };
    error = sceGxmSetUniformDataF(buffer, color_param, 0, 4, values);
    if (error < 0)
        return error;
    return sceGxmDraw(context, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, indices, 4);
}

static int draw_rows(SceGxmContext *context, int first_row, int row_count) {
    int error = sceGxmBeginScene(context, 0, target, NULL, NULL, NULL, &surface, NULL);
    if (error < 0)
        return error;
    render_draw_into(context);
    sceGxmSetViewport(context, SIZE / 2.0f, SIZE / 2.0f, SIZE / 2.0f, -SIZE / 2.0f, 0.0f, 1.0f);
    sceGxmSetVertexProgram(context, vertex_program);
    sceGxmSetFragmentProgram(context, fragment_program);
    error = sceGxmSetVertexStream(context, 0, vertices);
    for (int i = 0; i < row_count * CELLS && error >= 0; i++)
        error = draw_cell(context, i % CELLS, first_row + i / CELLS);
    const int end = sceGxmEndScene(context, NULL, NULL);
    return error < 0 ? error : end;
}

static void draw_all(const char *name, SceGxmContext *context, int scenes) {
    for (int i = 0; i < SIZE * SIZE; i++)
        pixels[i] = BACKGROUND;
    int error = 0;
    for (int scene = 0; scene < scenes && error >= 0; scene++)
        error = draw_rows(context, scene * CELLS / scenes, CELLS / scenes);
    sceGxmFinish(context);
    PRINTF(error, "%s: first error", name);

    int drawn = 0, right = 0;
    for (int cell = 0; cell < CELLS * CELLS; cell++) {
        const int column = cell % CELLS, row = cell / CELLS;
        int drawn_pixels = 0, right_pixels = 0;
        for (int i = 0; i < CELL_SIZE * CELL_SIZE; i++) {
            const int x = column * CELL_SIZE + i % CELL_SIZE, y = row * CELL_SIZE + i / CELL_SIZE;
            const unsigned int pixel = pixels[y * SIZE + x];
            drawn_pixels += pixel != BACKGROUND;
            right_pixels += pixel == cell_color(column, row);
        }
        drawn += drawn_pixels == CELL_SIZE * CELL_SIZE;
        right += right_pixels == CELL_SIZE * CELL_SIZE;
    }
    PRINTF(drawn, "%s: cells that were drawn", name);
    PRINTF(right, "%s: cells with their color", name);
}

int main(void) {
    set_up();
    draw_all("enough memory", render_context, 1);
    draw_all("one scene", small_context, 1);
    draw_all("16 scenes", small_context, 16);
    render_draw_into(NULL);
    PRINT("destroy the context", sceGxmDestroyContext(small_context));
    test_exit();
    return 0;
}
