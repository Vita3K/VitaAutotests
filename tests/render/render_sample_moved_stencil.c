// Checks what textures sample from depth and stencil memory when scenes combine the same depth with another stencil, or
// the same stencil with another depth.
// Each case has two depth memories and two stencil memories of its own, 64 by 64 samples each, in USER_RW_UNCACHE
// memory. All surfaces are linear DF32_S8 or, without a depth memory, S8, with a stride of 64 and force store on. The
// scenes run one after another and each is waited for. One that doesn't load draws one value over everything. One that
// loads has force load on, begins with the depth and stencil of its own memory, and draws only over the left half.
// Value v is a depth of about v / 255 whose lowest byte is v, and a stencil of v. An F32 texture gives the shader the
// bytes of the depth, so its red is v, and a U8 texture of the stencil gives v too.
// Then each memory that a scene stored to is drawn 1:1 with point filtering over an A8B8G8R8 output of its own, which
// only gets red. Nothing reads the memory before. The test prints how many pixels of each half have the value that was
// last stored there. The value of a depth can be 1 away.
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define SAMPLES (SIZE * SIZE)
#define HALF (SIZE / 2)
#define MAX_SCENES 3
#define MEMORIES 4
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
// Room for four bytes for each sample
#define PLANE_BYTES (SAMPLES * 4)
// The memories, an output for each, and the color surface of the scenes
#define CASE_BYTES ((2 * MEMORIES + 1) * PLANE_BYTES)

// Also the place in the memory of a case
typedef enum { NONE = -1, DEPTH_A, DEPTH_B, STENCIL_A, STENCIL_B } memory_index;

static const char *const memory_names[MEMORIES] = { "depth A", "depth B", "stencil A", "stencil B" };

typedef struct stencil_scene {
    memory_index depth, stencil;
    int load;
    // 0 means there is no scene
    unsigned int value;
} stencil_scene;

typedef struct stencil_case {
    const char *name;
    stencil_scene scenes[MAX_SCENES];
} stencil_case;

static const stencil_case cases[] = {
    { "same depth, other stencil", { { DEPTH_A, STENCIL_A, 0, 0x40 }, { DEPTH_A, STENCIL_B, 0, 0x80 } } },
    { "same stencil, other depth", { { DEPTH_A, STENCIL_A, 0, 0x40 }, { DEPTH_B, STENCIL_A, 0, 0x80 } } },
    { "stencil moves and comes back",
      { { DEPTH_A, STENCIL_A, 0, 0x40 }, { DEPTH_A, STENCIL_B, 0, 0x80 }, { DEPTH_A, STENCIL_A, 1, 0xC0 } } },
    { "depth moves and comes back",
      { { DEPTH_A, STENCIL_A, 0, 0x40 }, { DEPTH_B, STENCIL_A, 0, 0x80 }, { DEPTH_A, STENCIL_A, 1, 0xC0 } } },
    { "stencils are swapped",
      { { DEPTH_A, STENCIL_A, 0, 0x40 }, { DEPTH_B, STENCIL_B, 0, 0x80 }, { DEPTH_A, STENCIL_B, 1, 0xC0 } } },
    { "stencil alone, then other stencil",
      { { DEPTH_A, STENCIL_A, 0, 0x40 }, { NONE, STENCIL_A, 0, 0x80 }, { DEPTH_A, STENCIL_B, 0, 0xC0 } } },
    { "other stencil alone, then loaded",
      { { DEPTH_A, STENCIL_A, 0, 0x40 }, { NONE, STENCIL_B, 0, 0x80 }, { DEPTH_A, STENCIL_B, 1, 0xC0 } } },
};

static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *color_program, *red_program;

static float find_depth(unsigned int value) {
    union {
        float depth;
        unsigned int word;
    } bits = { value / 255.0f };
    bits.word = (bits.word & ~0xFFu) | value;
    return bits.depth;
}

static int init_color(SceGxmColorSurface *color, volatile void *memory) {
    return sceGxmColorSurfaceInit(color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                  SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                  SIZE, (void *)memory);
}

static int run_scene(const stencil_scene *scene, volatile unsigned char *memory) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface surface;
    int error = init_color(&color, memory + 2 * MEMORIES * PLANE_BYTES);
    if (error == 0)
        error = sceGxmDepthStencilSurfaceInit(
            &surface, scene->depth == NONE ? SCE_GXM_DEPTH_STENCIL_FORMAT_S8 : SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8,
            SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE,
            scene->depth == NONE ? NULL : (void *)(memory + scene->depth * PLANE_BYTES),
            (void *)(memory + scene->stencil * PLANE_BYTES));
    if (error < 0)
        return error;
    sceGxmDepthStencilSurfaceSetForceStoreMode(&surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    if (scene->load)
        sceGxmDepthStencilSurfaceSetForceLoadMode(&surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    error = render_begin_surface(target, NULL, &color, &surface, SIZE, SIZE);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontStencilRef(render_context, scene->value);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                              SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    render_rect(color_program, 0, 0, scene->load ? HALF : SIZE, SIZE, find_depth(scene->value), 0xFFFFFFFF);
    return render_end_surface();
}

static void sample_memory(const stencil_case *test, int index, const unsigned int expected[2],
                          volatile unsigned char *memory) {
    volatile unsigned int *output = (volatile unsigned int *)(memory + (MEMORIES + index) * PLANE_BYTES);
    for (int i = 0; i < SAMPLES; i++)
        output[i] = 0;
    SceGxmTexture texture;
    SceGxmColorSurface color;
    int error = sceGxmTextureInitLinear(&texture, (const void *)(memory + index * PLANE_BYTES),
                                        index < STENCIL_A ? SCE_GXM_TEXTURE_FORMAT_F32_R : SCE_GXM_TEXTURE_FORMAT_U8_R,
                                        SIZE, SIZE, 0);
    if (error == 0)
        error = init_color(&color, output);
    if (error == 0)
        error = render_begin_surface(target, NULL, &color, NULL, SIZE, SIZE);
    if (error == 0) {
        sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
        sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
        render_textured_rect(red_program, &texture, 0, 0, SIZE, SIZE, 0, 0, 1, 1);
        error = render_end_surface();
    }
    if (error < 0) {
        PRINTF(error, "%s, %s: error", test->name, memory_names[index]);
        return;
    }
    const unsigned int tolerance = index < STENCIL_A ? 1 : 0;
    int right[2] = { 0, 0 };
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            const unsigned int value = expected[x / HALF];
            const unsigned int pixel = output[y * SIZE + x];
            right[x / HALF] += pixel >= value - tolerance && pixel <= value + tolerance;
        }
    }
    PRINTF(right[0], "%s, %s: left pixels with 0x%02X", test->name, memory_names[index], expected[0]);
    PRINTF(right[1], "%s, %s: right pixels with 0x%02X", test->name, memory_names[index], expected[1]);
}

static void run_case(const stencil_case *test, volatile unsigned char *memory) {
    // The values of both halves of each memory. 0 means nothing stored there.
    unsigned int expected[MEMORIES][2] = { { 0 } };
    for (int i = 0; i < MAX_SCENES && test->scenes[i].value != 0; i++) {
        const stencil_scene *scene = &test->scenes[i];
        const int error = run_scene(scene, memory);
        PRINTF(error, "%s: scene %d", test->name, i);
        if (error < 0)
            return;
        for (int half = 0; half < (scene->load ? 1 : 2); half++) {
            if (scene->depth != NONE)
                expected[scene->depth][half] = scene->value;
            expected[scene->stencil][half] = scene->value;
        }
    }
    for (int i = 0; i < MEMORIES; i++)
        if (expected[i][0] != 0)
            sample_memory(test, i, expected[i], memory);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    // The textures have one component, and the shader takes four
    static const SceGxmBlendInfo red_only
        = { SCE_GXM_COLOR_MASK_R,      SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FACTOR_ONE,
            SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO };
    color_program = render_color_program(NULL);
    red_program = render_texture_program(&red_only);
    PRINT("create the programs", color_program == NULL || red_program == NULL ? -1 : 0);
    int error = 0;
    volatile unsigned char *memory
        = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, COUNT(cases) * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    if (created < 0 || color_program == NULL || red_program == NULL || memory == NULL)
        test_exit();

    for (unsigned int i = 0; i < COUNT(cases); i++)
        run_case(&cases[i], memory + i * CASE_BYTES);
    test_exit();
    return 0;
}
