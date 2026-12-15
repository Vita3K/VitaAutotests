// What a scene draws when it executes the same command list more than once, or executes a list with
// draws of the immediate context around it. Each case is one frame cleared to opaque black. A
// deferred context records, after the frame begins, one command list that draws a rectangle over
// the middle of the frame in 0x40 in every channel, with additive blending (ONE, ONE). The
// immediate context draws the same rectangle in 0x10 with the same blending. After the frame is on
// the display the test prints the pixel in the middle of the rectangle and one outside it.
//
// The cases: the list once (L); the list twice (LL); the list, an immediate draw, then the list again
// (LDL); an immediate draw, the list, then an immediate draw (DLD); and the list three times (LLL).
//
// On a PS Vita a list executed again in the same scene is drawn only once, and
// what the scene drew between the two executions is lost: L and DLD give 0xFF404040 and 0xFF606060,
// but LL, LDL and LLL all give 0xFF404040, as if the scene went from the first execution straight
// on after the last one. Outside the rectangle stays 0xFF000000.
#include <psp2/display.h>
#include <psp2/gxm.h>

#include "render.h"
#include "test.h"

#define KIB 0x400
#define RING_SIZE (64 * KIB)
#define CASES 5

int sceGxmSetDeferredContextVdmBuffer(SceGxmContext *context, void *mem, unsigned int size);
int sceGxmSetDeferredContextVertexBuffer(SceGxmContext *context, void *mem, unsigned int size);
int sceGxmSetDeferredContextFragmentBuffer(SceGxmContext *context, void *mem, unsigned int size);

static char deferred_host_mem[SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE] __attribute__((aligned(16)));
static SceGxmContext *deferred;
static char *rings;
static SceGxmCommandList list;

// The deferred context gets its buffers before each list, so these only run if a list runs out
static void *no_memory(void *args, SceSize requested, SceSize *size) {
    (void)args;
    (void)requested;
    *size = 0;
    return NULL;
}

static unsigned int pixel(int x, int y) {
    SceDisplayFrameBuf fb = { .size = sizeof(fb) };
    if (sceDisplayGetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME) < 0 || fb.base == NULL)
        return 0xDEADBEEF;
    return ((const unsigned int *)fb.base)[y * fb.pitch + x];
}

// Records the list again each frame, since its vertices live in the frame's vertex memory
static int record_list(SceGxmFragmentProgram *add) {
    int result = sceGxmSetDeferredContextVdmBuffer(deferred, rings, RING_SIZE);
    result |= sceGxmSetDeferredContextVertexBuffer(deferred, rings + RING_SIZE, RING_SIZE);
    result |= sceGxmSetDeferredContextFragmentBuffer(deferred, rings + 2 * RING_SIZE, RING_SIZE);
    if (result < 0)
        return result;
    result = sceGxmBeginCommandList(deferred);
    if (result < 0)
        return result;
    render_draw_into(deferred);
    render_rect(add, 240, 136, 720, 408, 0.5f, 0x40404040);
    render_draw_into(NULL);
    return sceGxmEndCommandList(deferred, &list);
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
    PRINT("get memory for the deferred buffers", rings != NULL);

    const SceGxmBlendInfo add_info = { SCE_GXM_COLOR_MASK_ALL,  SCE_GXM_BLEND_FUNC_ADD,   SCE_GXM_BLEND_FUNC_ADD,
                                       SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE,
                                       SCE_GXM_BLEND_FACTOR_ONE };
    SceGxmFragmentProgram *add = render_color_program(&add_info);
    PRINT("make the additive fragment program", add != NULL);

    static const char *const cases[CASES] = { "L", "LL", "LDL", "DLD", "LLL" };
    for (int i = 0; i < CASES; i++) {
        render_begin();
        render_clear(0xFF000000);
        int result = record_list(add);
        for (const char *step = cases[i]; *step && result == 0; step++) {
            if (*step == 'L') {
                result = sceGxmExecuteCommandList(render_context, &list);
            } else {
                render_rect(add, 240, 136, 720, 408, 0.5f, 0x10101010);
            }
        }
        const int ended = render_end();
        PRINTF(result < 0 ? result : ended, "%s: result", cases[i]);
        PRINTF(pixel(RENDER_WIDTH / 2, RENDER_HEIGHT / 2), "%s: middle of the rectangle", cases[i]);
        PRINTF(pixel(16, 16), "%s: outside the rectangle", cases[i]);
    }

    PRINT("destroy the deferred context", sceGxmDestroyDeferredContext(deferred));
    test_exit();
    return 0;
}
