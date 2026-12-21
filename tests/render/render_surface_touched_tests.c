// Checks whether a draw whose fragments all fail the depth or the stencil test, or that has its
// fragment program disabled, still counts as touching a 32 by 32 tile of the color surface, so that
// the scene writes that tile back. The color surface is SE5M9M9M9_BGR, linear, 128 by 64 pixels with
// a stride of 128, a 64 bit output register and HALF4 output, at the base of a 64 KiB USER_RW_UNCACHE
// block. Before each case every word of that block gets 0x80040201, a value the reload of a written
// back tile turns into 0x44020100, so a word still holding 0x80040201 was not written back, a word of
// 0x44020100 was reloaded and stored again, and a word of 0x7C060301 holds the gray 0xFF808080 a case
// draws. The depth stencil surface is S8D24, tiled, 128 by 64 with a stride of 128 and no stencil
// data, in its own 64 KiB USER_RW_UNCACHE block, with force load and force store disabled. The render
// target is 128 by 64.
// Each case is one scene that sets the region clip to none, sets its state, and draws one gray
// rectangle from (4, 4) to (12, 12) at depth 0.5, inside tile (0, 0). Unless a case says otherwise
// the depth function is ALWAYS with depth writes off, the stencil function ALWAYS with every op KEEP,
// the background depth 1 and the background stencil 0. The cases:
// - control
// - depth never: the depth function NEVER
// - depth less, background 0.25: the depth function LESS with a background depth of 0.25
// - stencil never: the stencil function NEVER
// - stencil equal 1, background 0: the stencil function EQUAL with a reference of 1
// - fragment program disabled: sceGxmSetFrontFragmentProgramEnable with DISABLED before the draw
// - depth never, then control: the depth never rectangle, then the control rectangle from (68, 36)
//   to (76, 44) inside tile (2, 1), to show the scene still writes back
// Each case prints its begin scene and render results, then for each of the 8 tiles of the surface
// the words that were reloaded and stored again and the words that hold the gray, all read after the
// scene ended, and the count of other words in the block.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 128
#define HEIGHT 64
#define BLOCK_BYTES (64 * 1024)
#define BLOCK_WORDS (BLOCK_BYTES / 4)
#define TILE 32
#define FILL_WORD 0x80040201u
#define RELOADED_WORD 0x44020100u
#define GRAY_WORD 0x7C060301u
#define GRAY 0xFF808080u

enum state {
    STATE_CONTROL,
    STATE_DEPTH_NEVER,
    STATE_DEPTH_LESS,
    STATE_STENCIL_NEVER,
    STATE_STENCIL_EQUAL,
    STATE_PROGRAM_DISABLED,
    STATE_DEPTH_NEVER_THEN_CONTROL,
};

static const struct {
    const char *name;
    enum state state;
} cases[] = {
    { "control", STATE_CONTROL },
    { "depth never", STATE_DEPTH_NEVER },
    { "depth less, background 0.25", STATE_DEPTH_LESS },
    { "stencil never", STATE_STENCIL_NEVER },
    { "stencil equal 1, background 0", STATE_STENCIL_EQUAL },
    { "fragment program disabled", STATE_PROGRAM_DISABLED },
    { "depth never, then control", STATE_DEPTH_NEVER_THEN_CONTROL },
};

static volatile unsigned int *color_words;
static void *depth_mem;
static SceGxmColorSurface color_surface;
static SceGxmDepthStencilSurface depth_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

static void depth_func(SceGxmDepthFunc func) {
    sceGxmSetFrontDepthFunc(render_context, func);
    sceGxmSetBackDepthFunc(render_context, func);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
}

static void stencil_func(SceGxmStencilFunc func, unsigned int ref) {
    sceGxmSetFrontStencilFunc(render_context, func, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                              SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
    sceGxmSetBackStencilFunc(render_context, func, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                             SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
    sceGxmSetFrontStencilRef(render_context, ref);
    sceGxmSetBackStencilRef(render_context, ref);
}

static int setup_depth(float background) {
    const int result = sceGxmDepthStencilSurfaceInit(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                                     SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, WIDTH, depth_mem, NULL);
    if (result < 0)
        return result;
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth_surface, background);
    sceGxmDepthStencilSurfaceSetBackgroundStencil(&depth_surface, 0);
    sceGxmDepthStencilSurfaceSetForceLoadMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
    return 0;
}

static void report(const char *name) {
    int other = 0;
    for (int t = 0; t < (WIDTH / TILE) * (HEIGHT / TILE); t++) {
        const int tx = t % (WIDTH / TILE), ty = t / (WIDTH / TILE);
        int reloaded = 0, gray = 0;
        for (int y = ty * TILE; y < (ty + 1) * TILE; y++) {
            for (int x = tx * TILE; x < (tx + 1) * TILE; x++) {
                const unsigned int word = color_words[y * WIDTH + x];
                reloaded += word == RELOADED_WORD;
                gray += word == GRAY_WORD;
            }
        }
        PRINTF(reloaded, "%s: tile (%d, %d) words reloaded and stored", name, tx, ty);
        PRINTF(gray, "%s: tile (%d, %d) gray words", name, tx, ty);
    }
    for (int i = 0; i < BLOCK_WORDS; i++) {
        const unsigned int word = color_words[i];
        // Past the surface only the fill is expected, since no tile lies there
        if (i >= WIDTH * HEIGHT)
            other += word != FILL_WORD;
        else
            other += word != FILL_WORD && word != RELOADED_WORD && word != GRAY_WORD;
    }
    PRINTF(other, "%s: other words in the block", name);
}

static void run_case(const char *name, enum state state) {
    for (int i = 0; i < BLOCK_WORDS; i++)
        color_words[i] = FILL_WORD;
    const int init = setup_depth(state == STATE_DEPTH_LESS ? 0.25f : 1.0f);
    PRINTF(init, "%s: set up the depth surface", name);
    if (init < 0)
        return;
    const int begin = render_begin_surface(target, NULL, &color_surface, &depth_surface, WIDTH, HEIGHT);
    if (begin >= 0) {
        sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_NONE, 0, 0, 0, 0);
        depth_func(state == STATE_DEPTH_NEVER || state == STATE_DEPTH_NEVER_THEN_CONTROL ? SCE_GXM_DEPTH_FUNC_NEVER
                   : state == STATE_DEPTH_LESS                                        ? SCE_GXM_DEPTH_FUNC_LESS
                                                                                      : SCE_GXM_DEPTH_FUNC_ALWAYS);
        stencil_func(state == STATE_STENCIL_NEVER   ? SCE_GXM_STENCIL_FUNC_NEVER
                     : state == STATE_STENCIL_EQUAL ? SCE_GXM_STENCIL_FUNC_EQUAL
                                                    : SCE_GXM_STENCIL_FUNC_ALWAYS,
                     state == STATE_STENCIL_EQUAL ? 1 : 0);
        if (state == STATE_PROGRAM_DISABLED)
            sceGxmSetFrontFragmentProgramEnable(render_context, SCE_GXM_FRAGMENT_PROGRAM_DISABLED);
        render_rect(program, 4, 4, 12, 12, 0.5f, GRAY);
        if (state == STATE_PROGRAM_DISABLED)
            sceGxmSetFrontFragmentProgramEnable(render_context, SCE_GXM_FRAGMENT_PROGRAM_ENABLED);
        if (state == STATE_DEPTH_NEVER_THEN_CONTROL) {
            depth_func(SCE_GXM_DEPTH_FUNC_ALWAYS);
            render_rect(program, 68, 36, 76, 44, 0.5f, GRAY);
        }
    }
    const int result = render_end_surface();
    PRINTF(begin, "%s: begin scene", name);
    PRINTF(result, "%s: render", name);
    if (begin >= 0)
        report(name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    color_words = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the color memory", error);
    depth_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the depth memory", error);
    if (color_words == NULL || depth_mem == NULL)
        test_exit();
    const int init = sceGxmColorSurfaceInit(&color_surface, SCE_GXM_COLOR_FORMAT_SE5M9M9M9_BGR,
                                            SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                            SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, WIDTH, HEIGHT, WIDTH,
                                            (void *)color_words);
    PRINT("set up the color surface", init);
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    program = render_color_program_output(NULL, SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4, &error);
    PRINT("make the color program", error);
    if (init < 0 || created < 0 || program == NULL)
        test_exit();
    for (unsigned int i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        run_case(cases[i].name, cases[i].state);
    test_exit();
    return 0;
}
