// Checks which depth a depth test compares a fragment with: the depth an earlier draw of the same
// scene wrote, or the 24 bit value an S8D24 surface stores, and in a scene that loads the surface,
// which depth a stored value loads as. The color surface is a linear A8B8G8R8 surface of 64 by 64
// pixels and the depth stencil surface a linear S8D24 surface of 64 by 64 samples with no stencil
// data, each at the base of its own 64 KiB USER_RW_UNCACHE block, with force store enabled, a
// background depth of 1 and a background stencil of 0.
//
// Each case is a cell of 8 by 8 pixels, 8 to a row from (0, 0). A green rectangle A over the cell at
// depth a has the depth test ALWAYS and depth writes on. Then a green rectangle B over the cell at
// depth b has the depth function of the case, depth writes off, and the stencil test ALWAYS with
// REPLACE on depth pass and a reference of 1. So the stencil byte of a word is 1 where B passed the
// depth test and 0 where it failed, and its depth bits hold what A stored.
// - Scene 1, force load disabled: the A of each case but the "background" ones, then the B of each
//   case marked "one scene" or "background". A background B is tested against the background depth.
// - Scene 2, force load enabled: the B of each case marked "two scenes".
// The depths are float values that steps of 2^-24 / 8 near 2^-4, 2^-24 / 512 near 2^-10 and 2^-40
// near 2^-20 hold exactly. A depth d is stored as floor(d * 2^24) (render_depth_encode), so the
// cases tell a test on the float depth from one on the stored value, how fine the depth is that the
// test sees, and which depth a stored value loads as.
//
// The test prints the depth stencil word at the centre pixel (4, 4) of each cell.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define BLOCK_SIZE (64 * 1024)
#define BLOCK_WORDS (BLOCK_SIZE / 4)
#define FILL_WORD 0x5A5A5A5Au
#define GREEN 0xFF00FF00u
#define CELL 8
// One step of the stored value
#define STEP (1.0f / 16777216.0f)
#define B4 0.0625f
#define B10 (1.0f / 1024.0f)
#define B20 (1.0f / 1048576.0f)

// Where B is drawn: in scene 1 after A, in scene 2, or in scene 1 over a cell with no A
enum { ONE_SCENE, TWO_SCENES, BACKGROUND };

typedef struct precision_case {
    const char *name;
    int kind;
    SceGxmDepthFunc func;
    float a, b;
} precision_case;

static const precision_case cases[] = {
    { "one scene, LESS, b 1/8 step below a, same stored value", ONE_SCENE, SCE_GXM_DEPTH_FUNC_LESS,
      B4 + 0.25f * STEP, B4 + 0.125f * STEP },
    { "one scene, GREATER, b 1/8 step above a, same stored value", ONE_SCENE, SCE_GXM_DEPTH_FUNC_GREATER,
      B4 + 0.125f * STEP, B4 + 0.25f * STEP },
    { "one scene, EQUAL, b 1/4 step above a, same stored value", ONE_SCENE, SCE_GXM_DEPTH_FUNC_EQUAL,
      B4 + 0.25f * STEP, B4 + 0.5f * STEP },
    { "one scene, NOT_EQUAL, b 1/4 step above a, same stored value", ONE_SCENE, SCE_GXM_DEPTH_FUNC_NOT_EQUAL,
      B4 + 0.25f * STEP, B4 + 0.5f * STEP },
    { "one scene, LESS_EQUAL, b 1/4 step above a, same stored value", ONE_SCENE, SCE_GXM_DEPTH_FUNC_LESS_EQUAL,
      B4 + 0.25f * STEP, B4 + 0.5f * STEP },
    { "one scene, EQUAL, b = a", ONE_SCENE, SCE_GXM_DEPTH_FUNC_EQUAL, B4 + 0.25f * STEP, B4 + 0.25f * STEP },
    { "one scene, LESS, b in the stored value below a's", ONE_SCENE, SCE_GXM_DEPTH_FUNC_LESS,
      B4 + 1.125f * STEP, B4 + 0.875f * STEP },
    { "one scene, LESS, b above a", ONE_SCENE, SCE_GXM_DEPTH_FUNC_LESS, B4 + 0.875f * STEP, B4 + 1.125f * STEP },
    { "one scene, LESS, near 2^-10, b 1/4 step below a", ONE_SCENE, SCE_GXM_DEPTH_FUNC_LESS,
      B10 + 0.5f * STEP, B10 + 0.25f * STEP },
    { "one scene, LESS, near 2^-10, b 1/32 step below a", ONE_SCENE, SCE_GXM_DEPTH_FUNC_LESS,
      B10 + 0.0625f * STEP, B10 + 0.03125f * STEP },
    { "one scene, LESS, near 2^-10, b 1/256 step below a", ONE_SCENE, SCE_GXM_DEPTH_FUNC_LESS,
      B10 + STEP / 128.0f, B10 + STEP / 256.0f },
    { "one scene, LESS, near 2^-10, b 1/512 step below a", ONE_SCENE, SCE_GXM_DEPTH_FUNC_LESS,
      B10 + STEP / 256.0f, B10 + STEP / 512.0f },
    { "one scene, LESS, near 0.75, b 1 step below a", ONE_SCENE, SCE_GXM_DEPTH_FUNC_LESS,
      0.75f + 2.0f * STEP, 0.75f + STEP },
    { "one scene, LESS, near 2^-20, b 2^-40 below a", ONE_SCENE, SCE_GXM_DEPTH_FUNC_LESS,
      B20 + 2.0f * STEP / 65536.0f, B20 + STEP / 65536.0f },
    { "one scene, LESS, a = 1, b = 1 - 2^-24", ONE_SCENE, SCE_GXM_DEPTH_FUNC_LESS, 1.0f, 1.0f - STEP },
    { "one scene, GREATER, a = 1 - 2^-24, b = 1", ONE_SCENE, SCE_GXM_DEPTH_FUNC_GREATER, 1.0f - STEP, 1.0f },
    { "one scene, GREATER, a = 1, b = 1.25", ONE_SCENE, SCE_GXM_DEPTH_FUNC_GREATER, 1.0f, 1.25f },
    { "two scenes, LESS, b 1/8 step below a, same stored value", TWO_SCENES, SCE_GXM_DEPTH_FUNC_LESS,
      B4 + 0.25f * STEP, B4 + 0.125f * STEP },
    { "two scenes, LESS, b below a and above its stored value", TWO_SCENES, SCE_GXM_DEPTH_FUNC_LESS,
      B4 + 0.875f * STEP, B4 + 0.5f * STEP },
    { "two scenes, LESS, b = a's stored value", TWO_SCENES, SCE_GXM_DEPTH_FUNC_LESS, B4 + 0.25f * STEP, B4 },
    { "two scenes, EQUAL, b = a", TWO_SCENES, SCE_GXM_DEPTH_FUNC_EQUAL, B4 + 0.25f * STEP, B4 + 0.25f * STEP },
    { "two scenes, EQUAL, b = a's stored value", TWO_SCENES, SCE_GXM_DEPTH_FUNC_EQUAL, B4 + 0.25f * STEP, B4 },
    { "two scenes, EQUAL, a = b = 0.75", TWO_SCENES, SCE_GXM_DEPTH_FUNC_EQUAL, 0.75f, 0.75f },
    { "two scenes, GREATER, a = 1 - 2^-24, b = 1", TWO_SCENES, SCE_GXM_DEPTH_FUNC_GREATER, 1.0f - STEP, 1.0f },
    { "two scenes, EQUAL, a = b = 1", TWO_SCENES, SCE_GXM_DEPTH_FUNC_EQUAL, 1.0f, 1.0f },
    { "two scenes, GREATER, b 1 step above a", TWO_SCENES, SCE_GXM_DEPTH_FUNC_GREATER,
      B4 + 0.25f * STEP, B4 + 1.25f * STEP },
    { "two scenes, EQUAL, a = b = 1 - 2^-24", TWO_SCENES, SCE_GXM_DEPTH_FUNC_EQUAL, 1.0f - STEP, 1.0f - STEP },
    { "two scenes, LESS, a = 1, b = 1 - 2^-24", TWO_SCENES, SCE_GXM_DEPTH_FUNC_LESS, 1.0f, 1.0f - STEP },
    { "two scenes, EQUAL, a = b = 1 - 2^-23", TWO_SCENES, SCE_GXM_DEPTH_FUNC_EQUAL,
      1.0f - 2.0f * STEP, 1.0f - 2.0f * STEP },
    { "two scenes, EQUAL, a = b = 2^-24", TWO_SCENES, SCE_GXM_DEPTH_FUNC_EQUAL, STEP, STEP },
    { "two scenes, EQUAL, a = b = 0", TWO_SCENES, SCE_GXM_DEPTH_FUNC_EQUAL, 0.0f, 0.0f },
    { "background 1, LESS, b = 1 - 2^-24", BACKGROUND, SCE_GXM_DEPTH_FUNC_LESS, 0.0f, 1.0f - STEP },
    { "background 1, LESS, b = 1", BACKGROUND, SCE_GXM_DEPTH_FUNC_LESS, 0.0f, 1.0f },
    { "background 1, EQUAL, b = 1", BACKGROUND, SCE_GXM_DEPTH_FUNC_EQUAL, 0.0f, 1.0f },
    { "background 1, EQUAL, b = 1 - 2^-24", BACKGROUND, SCE_GXM_DEPTH_FUNC_EQUAL, 0.0f, 1.0f - STEP },
};

#define CASES ((int)(sizeof(cases) / sizeof(cases[0])))

static unsigned int *color_mem;
static unsigned int *depth_mem;
static SceGxmColorSurface color_surface;
static SceGxmDepthStencilSurface depth_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

static void fill_words(unsigned int *mem, int count, unsigned int value) {
    volatile unsigned int *words = mem;
    for (int i = 0; i < count; i++)
        words[i] = value;
}

static void setup(void) {
    int error = 0;
    color_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the color memory", error);
    depth_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the depth memory", error);
    if (color_mem == NULL || depth_mem == NULL)
        test_exit();
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    program = render_color_program(NULL);
    PRINT("create the color program", program == NULL ? -1 : 0);
    if (created < 0 || program == NULL)
        test_exit();
}

static int setup_surfaces(void) {
    const int color = sceGxmColorSurfaceInit(&color_surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                                             SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                             SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE, color_mem);
    if (color < 0)
        return color;
    const int depth = sceGxmDepthStencilSurfaceInit(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                                    SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, depth_mem, NULL);
    if (depth < 0)
        return depth;
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth_surface, 1.0f);
    sceGxmDepthStencilSurfaceSetBackgroundStencil(&depth_surface, 0);
    sceGxmDepthStencilSurfaceSetForceLoadMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    return 0;
}

static void cell_rect(int i, float z) {
    const float x = (float)((i % 8) * CELL), y = (float)((i / 8) * CELL);
    render_rect(program, x, y, x + CELL, y + CELL, z, GREEN);
}

// Rectangle A of every case: the depth test always passes and writes the depth
static void draw_a(void) {
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    for (int i = 0; i < CASES; i++)
        if (cases[i].kind != BACKGROUND)
            cell_rect(i, cases[i].a);
}

// Rectangle B of the cases of a scene: the case's depth test, no depth writes, stencil 1 on depth pass
static void draw_b(int second_scene) {
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                              SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    sceGxmSetBackStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                             SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    sceGxmSetFrontStencilRef(render_context, 1);
    sceGxmSetBackStencilRef(render_context, 1);
    for (int i = 0; i < CASES; i++) {
        if ((cases[i].kind == TWO_SCENES) != second_scene)
            continue;
        sceGxmSetFrontDepthFunc(render_context, cases[i].func);
        sceGxmSetBackDepthFunc(render_context, cases[i].func);
        cell_rect(i, cases[i].b);
    }
}

// Draws a scene and returns its result. A scene that fails to begin is not ended.
static int scene(int second_scene) {
    const int begin = render_begin_surface(target, NULL, &color_surface, &depth_surface, SIZE, SIZE);
    PRINT(second_scene ? "scene 2: begin scene" : "scene 1: begin scene", begin);
    if (begin < 0)
        return begin;
    if (!second_scene)
        draw_a();
    draw_b(second_scene);
    const int result = render_end_surface();
    PRINT(second_scene ? "scene 2: render" : "scene 1: render", result);
    return result;
}

int main(void) {
    const int init = render_init();
    PRINT("set up rendering", init);
    if (init < 0)
        test_exit();
    setup();
    fill_words(color_mem, BLOCK_WORDS, FILL_WORD);
    fill_words(depth_mem, BLOCK_WORDS, FILL_WORD);
    const int surfaces = setup_surfaces();
    PRINT("set up the surfaces", surfaces);
    if (surfaces < 0)
        test_exit();
    if (scene(0) < 0)
        test_exit();
    sceGxmDepthStencilSurfaceSetForceLoadMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    if (scene(1) < 0)
        test_exit();
    const volatile unsigned int *words = depth_mem;
    for (int i = 0; i < CASES; i++) {
        const unsigned int x = (i % 8) * CELL + CELL / 2, y = (i / 8) * CELL + CELL / 2;
        PRINTF(words[y * SIZE + x], "%s", cases[i].name);
    }
    test_exit();
    return 0;
}
