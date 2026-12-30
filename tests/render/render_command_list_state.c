// The state that draws use after a scene executed a command list, and in the next list of the same deferred context.
//
// The immediate context sets a state, executes a list whose draws have other states and other programs, and draws two
// rectangles without setting the state again. In the second half a list sets a state, and the next list draws the two
// rectangles without setting it. Each case is a frame of its own that starts black. A line has the color of a pixel in
// the middle of both rectangles, and one of a rectangle that the list, or the first of the two lists, draws before it
// changes the state.
//
// The left rectangle has the other winding than the right one, a depth of 0.25 instead of 0.75, and is above the other
// one, so that a state can let only one of them through. For the visibility test another line has two counters: the
// first one is for both rectangles, which have 12800 (0x3200) pixels each, and the second one for the list.
#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define RING_SIZE (64 * 1024)
#define LEFT 0xFF2040FF
#define RIGHT 0xFF40FF20
#define LIST 0xFFFF8040
#define CORES 4
#define COUNTERS 16

int sceGxmSetDeferredContextVdmBuffer(SceGxmContext *context, void *mem, unsigned int size);
int sceGxmSetDeferredContextVertexBuffer(SceGxmContext *context, void *mem, unsigned int size);
int sceGxmSetDeferredContextFragmentBuffer(SceGxmContext *context, void *mem, unsigned int size);

enum state {
    CULL,
    DEPTH,
    STENCIL,
    TWO_SIDED,
    FRAGMENT_PROGRAM,
    VIEWPORT,
    VIEWPORT_ENABLE,
    REGION_CLIP,
    NO_REGION_CLIP,
    VISIBILITY,
    STATES
};

static const char *const names[STATES] = { "cull mode",      "depth function", "stencil function", "two sided",
                                           "fragment program", "viewport",     "viewport enable",  "region clip",
                                           "no region clip", "visibility test" };

static char deferred_host_mem[SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE] __attribute__((aligned(16)));
static SceGxmContext *deferred;
static char *rings;
static unsigned short *indices;
static SceGxmFragmentProgram *flat, *add, *textured;
static SceGxmTexture texture;
static volatile unsigned int *counters;

// The deferred context gets its buffers before each list, so these only run if a list runs out
static void *no_memory(void *args, SceSize requested, SceSize *size) {
    (void)args;
    (void)requested;
    *size = 0;
    return NULL;
}

static unsigned int get_pixel(int x, int y) {
    SceDisplayFrameBuf fb = { .size = sizeof(fb) };
    if (sceDisplayGetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME) < 0 || fb.base == NULL)
        return 0xDEADBEEF;
    return ((const unsigned int *)fb.base)[y * fb.pitch + x];
}

// Lets one of the two rectangles through, or the other one
static void set_state(SceGxmContext *context, enum state state, int other) {
    switch (state) {
    case CULL: sceGxmSetCullMode(context, other ? SCE_GXM_CULL_CCW : SCE_GXM_CULL_CW); break;
    case DEPTH:
        sceGxmSetFrontDepthFunc(context, other ? SCE_GXM_DEPTH_FUNC_LESS : SCE_GXM_DEPTH_FUNC_GREATER);
        break;
    case STENCIL:
        sceGxmSetFrontStencilFunc(context, other ? SCE_GXM_STENCIL_FUNC_NEVER : SCE_GXM_STENCIL_FUNC_EQUAL,
                                  SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xFF,
                                  0xFF);
        sceGxmSetFrontStencilRef(context, other ? 1 : 0);
        break;
    case TWO_SIDED:
        sceGxmSetTwoSidedEnable(context, other ? SCE_GXM_TWO_SIDED_DISABLED : SCE_GXM_TWO_SIDED_ENABLED);
        sceGxmSetBackStencilFunc(context, other ? SCE_GXM_STENCIL_FUNC_ALWAYS : SCE_GXM_STENCIL_FUNC_NEVER,
                                 SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
        break;
    case FRAGMENT_PROGRAM:
        // This one lets both through, or none
        sceGxmSetFrontFragmentProgramEnable(context, other ? SCE_GXM_FRAGMENT_PROGRAM_ENABLED
                                                           : SCE_GXM_FRAGMENT_PROGRAM_DISABLED);
        break;
    case VIEWPORT:
        // Moves the left rectangle to where the right one is, or the other way around
        sceGxmSetViewport(context, RENDER_WIDTH / 2.0f + (other ? -400 : 400), RENDER_WIDTH / 2.0f,
                          RENDER_HEIGHT / 2.0f + (other ? -256 : 256), -(RENDER_HEIGHT / 2.0f), 0, 1);
        break;
    case VIEWPORT_ENABLE:
        sceGxmSetViewportEnable(context, other ? SCE_GXM_VIEWPORT_DISABLED : SCE_GXM_VIEWPORT_ENABLED);
        break;
    case REGION_CLIP:
        sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, other ? 288 : 0, RENDER_WIDTH - 1,
                            other ? RENDER_HEIGHT - 1 : 255);
        break;
    case NO_REGION_CLIP:
        sceGxmSetRegionClip(context, other ? SCE_GXM_REGION_CLIP_OUTSIDE : SCE_GXM_REGION_CLIP_NONE, 0, 0, 31, 31);
        break;
    case VISIBILITY:
        sceGxmSetFrontVisibilityTestIndex(context, other ? 2 : 1);
        sceGxmSetFrontVisibilityTestOp(context, other ? SCE_GXM_VISIBILITY_TEST_OP_SET
                                                      : SCE_GXM_VISIBILITY_TEST_OP_INCREMENT);
        sceGxmSetFrontVisibilityTestEnable(context, SCE_GXM_VISIBILITY_TEST_ENABLED);
        break;
    default: break;
    }
}

// What set_state() changes and render_draw_into() doesn't set
static void reset_state(SceGxmContext *context) {
    sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_NONE, 0, 0, RENDER_WIDTH - 1, RENDER_HEIGHT - 1);
    sceGxmSetViewportEnable(context, SCE_GXM_VIEWPORT_ENABLED);
    sceGxmSetFrontVisibilityTestEnable(context, SCE_GXM_VISIBILITY_TEST_DISABLED);
    sceGxmSetFrontFragmentProgramEnable(context, SCE_GXM_FRAGMENT_PROGRAM_ENABLED);
}

static void draw_both(void) {
    const render_color_vertex left[4] = {
        { 200, 64, 0.25f, LEFT }, { 300, 64, 0.25f, LEFT }, { 200, 192, 0.25f, LEFT }, { 300, 192, 0.25f, LEFT }
    };
    const render_color_vertex right[4] = {
        { 600, 320, 0.75f, RIGHT }, { 600, 448, 0.75f, RIGHT }, { 700, 320, 0.75f, RIGHT }, { 700, 448, 0.75f, RIGHT }
    };
    render_colored(flat, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, left, 4);
    render_colored(flat, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, right, 4);
}

// Starts a list whose draws have the same state as those of a new frame
static int begin_list(void) {
    int result = sceGxmSetDeferredContextVdmBuffer(deferred, rings, RING_SIZE);
    if (result == 0)
        result = sceGxmSetDeferredContextVertexBuffer(deferred, rings + RING_SIZE, RING_SIZE);
    if (result == 0)
        result = sceGxmSetDeferredContextFragmentBuffer(deferred, rings + 2 * RING_SIZE, RING_SIZE);
    if (result == 0)
        result = sceGxmBeginCommandList(deferred);
    if (result == 0) {
        render_draw_into(deferred);
        reset_state(deferred);
    }
    return result;
}

// A depth of 0.5 everywhere for the depth function
static void begin_frame(void) {
    for (int i = 0; i < CORES * COUNTERS; i++)
        counters[i] = 0;
    render_begin();
    reset_state(render_context);
    render_clear(0xFF000000);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    render_rect(flat, 0, 0, RENDER_WIDTH, RENDER_HEIGHT, 0.5f, 0xFF000000);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
}

static unsigned int get_count(int index) {
    unsigned int count = 0;
    for (int core = 0; core < CORES; core++)
        count += counters[core * COUNTERS + index];
    return count;
}

static void end_frame(const char *when, const char *name, int result) {
    const int ended = render_end();
    char line[200];
    const int length = sceClibSnprintf(line, sizeof(line), "%s, %s: 0x%08x, %08x %08x, list %08x\n", when, name,
                                       result < 0 ? result : ended, get_pixel(250, 128), get_pixel(650, 384),
                                       get_pixel(450, 272));
    test_output(line, length);
    if (name == names[VISIBILITY]) {
        PRINTF(get_count(1), "%s, first counter", when);
        PRINTF(get_count(2), "%s, second counter", when);
    }
}

static void draw_after_list(enum state state) {
    begin_frame();
    SceGxmCommandList list;
    int result = begin_list();
    if (result == 0) {
        render_textured_rect(textured, &texture, 400, 240, 500, 304, 0, 0, 1, 1);
        set_state(deferred, state, 1);
        render_rect(flat, 0, 0, 16, 16, 0.5f, LIST);
        render_draw_into(NULL);
        result = sceGxmEndCommandList(deferred, &list);
    }
    set_state(render_context, state, 0);
    if (result == 0)
        result = sceGxmExecuteCommandList(render_context, &list);
    draw_both();
    end_frame("after a list", names[state], result);
}

static void draw_in_next_list(enum state state) {
    static SceGxmCommandList lists[2];
    begin_frame();
    int result = begin_list();
    if (result == 0) {
        render_textured_rect(textured, &texture, 400, 240, 500, 304, 0, 0, 1, 1);
        set_state(deferred, state, 0);
        result = sceGxmEndCommandList(deferred, &lists[0]);
    }
    if (result == 0)
        result = sceGxmExecuteCommandList(render_context, &lists[0]);
    // The buffers of the first list stay as they are, the second one goes behind it
    if (result == 0)
        result = sceGxmBeginCommandList(deferred);
    if (result == 0) {
        draw_both();
        result = sceGxmEndCommandList(deferred, &lists[1]);
    }
    render_draw_into(NULL);
    if (result == 0)
        result = sceGxmExecuteCommandList(render_context, &lists[1]);
    end_frame("in the next list", names[state], result);
}

// The draw after the list has the programs, the vertices and the uniforms of the one before it, and adds its color
static void draw_again(int with_texture) {
    begin_frame();
    SceGxmCommandList list;
    int result = begin_list();
    if (result == 0) {
        render_rect(flat, 400, 240, 500, 304, 0.5f, LIST);
        render_draw_into(NULL);
        result = sceGxmEndCommandList(deferred, &list);
    }
    if (with_texture)
        render_textured_rect(textured, &texture, 200, 64, 300, 192, 0, 0, 1, 1);
    else
        render_rect(add, 200, 64, 300, 192, 0.5f, 0x10203040);
    if (result == 0)
        result = sceGxmExecuteCommandList(render_context, &list);
    if (result == 0)
        result = sceGxmDraw(render_context, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, indices, 4);
    end_frame("the same draw again", with_texture ? "texture" : "vertex colors", result);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    SceGxmDeferredContextParams params = { 0 };
    params.hostMem = deferred_host_mem;
    params.hostMemSize = sizeof(deferred_host_mem);
    params.vdmCallback = no_memory;
    params.vertexCallback = no_memory;
    params.fragmentCallback = no_memory;
    PRINT("create the deferred context", sceGxmCreateDeferredContext(&params, &deferred));
    rings = render_texture_memory(3 * RING_SIZE);
    indices = render_texture_memory(4 * sizeof(*indices));
    unsigned int *texels = render_texture_memory(8 * 8 * 4);
    for (int i = 0; i < 4; i++)
        indices[i] = i;
    for (int i = 0; i < 8 * 8; i++)
        texels[i] = 0x40181008;
    PRINT("init the texture",
          sceGxmTextureInitLinear(&texture, texels, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 8, 8, 0));
    const SceGxmBlendInfo add_info = { SCE_GXM_COLOR_MASK_ALL,   SCE_GXM_BLEND_FUNC_ADD,   SCE_GXM_BLEND_FUNC_ADD,
                                       SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE,
                                       SCE_GXM_BLEND_FACTOR_ONE };
    flat = render_color_program(NULL);
    add = render_color_program(&add_info);
    textured = render_texture_program(&add_info);
    PRINT("create the programs", flat == NULL || add == NULL || textured == NULL ? -1 : 0);
    int error = 0;
    counters = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, CORES * COUNTERS * 4, &error);
    PRINT("allocate the counters", error);
    if (counters == NULL)
        test_exit();
    PRINT("set the visibility buffer",
          sceGxmSetVisibilityBuffer(render_context, (void *)counters, COUNTERS * sizeof(*counters)));

    for (int i = 0; i < STATES; i++)
        draw_after_list(i);
    draw_again(0);
    draw_again(1);
    for (int i = 0; i < STATES; i++)
        draw_in_next_list(i);
    PRINT("destroy the deferred context", sceGxmDestroyDeferredContext(deferred));
    test_exit();
    return 0;
}
