// Checks that a draw uses the vertices, the indices and the matrix that the GPU wrote to memory just before,
// when the CPU never read them. Everything is in USER_RW_UNCACHE memory mapped for GPU reads and writes, and
// every surface is A8B8G8R8 linear, 64x64 pixels.
// The CPU puts the input in a texture. A round uses memory that nothing used before:
// - a scene draws the texture over surface A with point filtering, so A holds the input
// - with a transfer, sceGxmTransferCopy copies A to B
// - a scene draws a rectangle over the whole output surface in one color, with the input in A or B
// Nothing waits on the CPU between them. The first scene sets the dependency the last one waits for, and with
// a transfer both scenes and the transfer have the transfer sync flags. After sceGxmFinish and
// sceGxmTransferFinish the test counts the pixels of the output surface that hold the color.
// Each input runs 8 rounds without the transfer, and 8 with it, and prints the sums. The vertices run once more
// with indices from 1 on, and the stream one vertex before A or B.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64u
#define PIXELS (SIZE * SIZE)
#define ROUNDS 8
#define COLOR(round) (0xFF000000u | ((round) + 1) * 0x102030u)
#define FORMAT SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR
#define LINEAR SCE_GXM_TRANSFER_LINEAR

enum { VERTICES, INDICES, MATRIX };

static const float matrix[16] = {
    2.0f / SIZE, 0, 0, 0, 0, -2.0f / SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
};
static const unsigned short indices[8] = { 0, 1, 2, 3, 1, 2, 3, 4 };

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_program, *texture_program;

static volatile unsigned int *surface_memory(unsigned int size) {
    int error = 0;
    void *memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size, &error);
    if (memory == NULL) {
        PRINT("allocate memory", error);
        test_exit();
    }
    return memory;
}

// The CPU's copies of the inputs, each as big as the texture
static void *input_memory[3];

// Starts a scene on the surface at memory. Returns the first error or 0.
static int begin_scene(volatile unsigned int *memory, unsigned int flags) {
    static const float half = SIZE / 2.0f;
    SceGxmColorSurface surface;
    int result = sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                        SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                        SIZE, SIZE, (void *)memory);
    if (result < 0)
        return result;
    result = sceGxmBeginScene(render_context, flags, target, NULL, NULL, NULL, &surface, NULL);
    if (result < 0)
        return result;
    render_draw_into(render_context);
    sceGxmSetViewport(render_context, half, half, half, -half, 0.0f, 1.0f);
    render_set_transform(matrix);
    return 0;
}

static void run_case(const char *name, int input, int transfer, int first_vertex) {
    volatile unsigned int *memory = surface_memory((3 * ROUNDS + 1) * PIXELS * 4);
    unsigned int drawn = 0;
    int error = 0;
    for (unsigned int round = 0; round < ROUNDS && error == 0; round++) {
        volatile unsigned int *a = memory + (3 * round + 1) * PIXELS;
        volatile unsigned int *b = a + PIXELS;
        volatile unsigned int *output = b + PIXELS;
        const render_color_vertex vertices[4] = {
            { 0, 0, 0, COLOR(round) },
            { SIZE, 0, 0, COLOR(round) },
            { 0, SIZE, 0, COLOR(round) },
            { SIZE, SIZE, 0, COLOR(round) },
        };
        const void *inputs[3];
        for (int i = 0; i < 3; i++)
            inputs[i] = input_memory[i];
        sceClibMemcpy(input_memory[VERTICES], vertices, sizeof(vertices));

        SceGxmTexture texture;
        error = sceGxmTextureInitLinear(&texture, inputs[input], SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, SIZE, SIZE, 0);
        if (error == 0)
            error = begin_scene(a, SCE_GXM_SCENE_FRAGMENT_SET_DEPENDENCY
                                       | (transfer ? SCE_GXM_SCENE_FRAGMENT_TRANSFER_SYNC : 0));
        if (error == 0) {
            render_textured_rect(texture_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
            error = sceGxmEndScene(render_context, NULL, NULL);
        }
        if (error == 0 && transfer)
            error = sceGxmTransferCopy(SIZE, SIZE, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE, FORMAT, LINEAR,
                                       (const void *)a, 0, 0, SIZE * 4, FORMAT, LINEAR, (void *)b, 0, 0, SIZE * 4, NULL,
                                       SCE_GXM_TRANSFER_FRAGMENT_SYNC | SCE_GXM_TRANSFER_VERTEX_SYNC, NULL);
        inputs[input] = (const void *)(transfer ? b : a);
        if (first_vertex) {
            inputs[VERTICES] = (const render_color_vertex *)inputs[VERTICES] - first_vertex;
            inputs[INDICES] = (const unsigned short *)inputs[INDICES] + 4;
        }
        if (error == 0)
            error = begin_scene(output, SCE_GXM_SCENE_VERTEX_WAIT_FOR_DEPENDENCY
                                            | (transfer ? SCE_GXM_SCENE_VERTEX_TRANSFER_SYNC : 0));
        if (error == 0) {
            // An empty rectangle, which sets the programs
            render_rect(color_program, 0, 0, 0, 0, 0, 0);
            error = sceGxmSetVertexStream(render_context, 0, inputs[VERTICES]);
            if (error == 0)
                error = sceGxmSetVertexDefaultUniformBuffer(render_context, inputs[MATRIX]);
            if (error == 0)
                error = sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16,
                                   inputs[INDICES], 4);
            const int end = sceGxmEndScene(render_context, NULL, NULL);
            if (error == 0)
                error = end;
        }
        sceGxmFinish(render_context);
        const int finish = sceGxmTransferFinish();
        if (error == 0)
            error = finish;
        for (unsigned int i = 0; i < PIXELS; i++)
            drawn += output[i] == COLOR(round);
    }
    PRINTF(error, "%s from a %s: scenes", name, transfer ? "transfer" : "scene");
    PRINTF(drawn, "%s from a %s: pixels drawn", name, transfer ? "transfer" : "scene");
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    color_program = render_color_program(NULL);
    texture_program = render_texture_program(NULL);
    if (created < 0 || color_program == NULL || texture_program == NULL)
        test_exit();
    for (int i = 0; i < 3; i++) {
        input_memory[i] = render_texture_memory(PIXELS * 4);
        if (input_memory[i] == NULL) {
            PRINT("allocate input memory", -1);
            test_exit();
        }
        sceClibMemset(input_memory[i], 0, PIXELS * 4);
    }
    sceClibMemcpy(input_memory[INDICES], indices, sizeof(indices));
    sceClibMemcpy(input_memory[MATRIX], matrix, sizeof(matrix));

    static const char *const names[3] = { "vertices", "indices", "matrix" };
    for (int transfer = 0; transfer < 2; transfer++) {
        for (int input = VERTICES; input <= MATRIX; input++)
            run_case(names[input], input, transfer, 0);
        run_case("later vertices", VERTICES, transfer, 1);
    }
    test_exit();
    return 0;
}
