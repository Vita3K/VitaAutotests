// What a draw returns when it uses a part that the depth stencil surface of the scene doesn't have:
// - depth functions other than NEVER and ALWAYS need a format with depth
// - stencil functions other than NEVER and ALWAYS need a format with stencil
// - mask updates need a format with a mask bit, DF32M or DF32M_S8, and their functions count as for other draws
// Otherwise the draw is refused with 0x805B001F. Depth writes and stencil operations are not checked. The functions of
// the back only count while two sided drawing is on.
// Each draw has a scene of its own, on a linear A8B8G8R8 surface of 32 by 32 pixels and a depth stencil surface that is
// neither loaded nor stored. A line has the results of the eight functions, from NEVER to ALWAYS.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 32
#define FUNCTIONS 8

static const struct {
    const char *name;
    SceGxmDepthStencilFormat format;
} formats[] = {
    { "no surface", 0 },
    { "DF32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32 },
    { "S8", SCE_GXM_DEPTH_STENCIL_FORMAT_S8 },
    { "DF32_S8", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8 },
    { "DF32M", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M },
    { "DF32M_S8", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M_S8 },
    { "S8D24", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24 },
    { "D16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16 },
};

enum side { FRONT, BACK, BACK_ONE_SIDED, MASK_UPDATE_FRONT, SIDES };

static const char *const side_names[SIDES] = { "front", "back", "back, one sided", "front, mask update" };

static SceGxmRenderTarget *target;
static SceGxmColorSurface surface;
static SceGxmFragmentProgram *program, *mask_program;

static void begin(const SceGxmDepthStencilSurface *depth) {
    render_begin_surface(target, NULL, &surface, depth, SIZE, SIZE);
}

static int draw(SceGxmFragmentProgram *fragment) {
    render_rect(fragment, 0, 0, SIZE, SIZE, 0.5f, 0xFFFFFFFFu);
    return render_end_surface();
}

static void set_side(enum side side) {
    sceGxmSetTwoSidedEnable(render_context, side == BACK ? SCE_GXM_TWO_SIDED_ENABLED : SCE_GXM_TWO_SIDED_DISABLED);
}

static int is_back(enum side side) {
    return side == BACK || side == BACK_ONE_SIDED;
}

static SceGxmFragmentProgram *program_of(enum side side) {
    return side == MASK_UPDATE_FRONT ? mask_program : program;
}

static int depth_function(const SceGxmDepthStencilSurface *depth, enum side side, int i) {
    const SceGxmDepthFunc func = (SceGxmDepthFunc)(SCE_GXM_DEPTH_FUNC_LESS * i);
    begin(depth);
    set_side(side);
    if (is_back(side))
        sceGxmSetBackDepthFunc(render_context, func);
    else
        sceGxmSetFrontDepthFunc(render_context, func);
    return draw(program_of(side));
}

static int stencil_function(const SceGxmDepthStencilSurface *depth, enum side side, int i) {
    const SceGxmStencilFunc func = (SceGxmStencilFunc)(SCE_GXM_STENCIL_FUNC_LESS * i);
    begin(depth);
    set_side(side);
    if (is_back(side))
        sceGxmSetBackStencilFunc(render_context, func, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                                 SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
    else
        sceGxmSetFrontStencilFunc(render_context, func, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                                  SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
    return draw(program_of(side));
}

static int only_writes(const SceGxmDepthStencilSurface *depth) {
    begin(depth);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                              SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    return draw(program);
}

static int mask_update(const SceGxmDepthStencilSurface *depth) {
    begin(depth);
    return draw(mask_program);
}

static void print_functions(const char *format, const char *part, enum side side,
                            const SceGxmDepthStencilSurface *depth,
                            int (*result)(const SceGxmDepthStencilSurface *depth, enum side side, int i)) {
    char line[160];
    int length = sceClibSnprintf(line, sizeof(line), "%s, %s, %s:", format, part, side_names[side]);
    for (int i = 0; i < FUNCTIONS; i++)
        length += sceClibSnprintf(line + length, sizeof(line) - length, " %X", (unsigned int)result(depth, side, i));
    length += sceClibSnprintf(line + length, sizeof(line) - length, "\n");
    test_output(line, length);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();

    int error = 0;
    void *pixels = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SIZE * SIZE * 4, &error);
    void *depth_memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SIZE * SIZE * 4, &error);
    void *stencil_memory = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SIZE * SIZE, &error);
    PRINT("make the memory", error);
    if (pixels == NULL || depth_memory == NULL || stencil_memory == NULL)
        test_exit();
    PRINT("make the surface",
          sceGxmColorSurfaceInit(&surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                 SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE,
                                 pixels));
    PRINT("make the render target", render_create_target(SIZE, SIZE, &target));
    program = render_color_program(NULL);
    mask_program = render_mask_update_program(&error);
    PRINT("make the mask update program", error);
    if (target == NULL || program == NULL || mask_program == NULL)
        test_exit();

    for (unsigned int i = 0; i < sizeof(formats) / sizeof(formats[0]); i++) {
        const char *name = formats[i].name;
        const SceGxmDepthStencilFormat format = formats[i].format;
        SceGxmDepthStencilSurface depth_stencil;
        const SceGxmDepthStencilSurface *depth = NULL;
        if (format != 0) {
            const int has_stencil = format == SCE_GXM_DEPTH_STENCIL_FORMAT_S8 ||
                format == SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8 || format == SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M_S8;
            error = sceGxmDepthStencilSurfaceInit(&depth_stencil, format, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, SIZE,
                                                  format == SCE_GXM_DEPTH_STENCIL_FORMAT_S8 ? NULL : depth_memory,
                                                  has_stencil ? stencil_memory : NULL);
            PRINTF(error, "%s: make the depth stencil surface", name);
            if (error < 0)
                continue;
            depth = &depth_stencil;
        }
        for (int side = FRONT; side < SIDES; side++) {
            print_functions(name, "depth", side, depth, depth_function);
            print_functions(name, "stencil", side, depth, stencil_function);
        }
        PRINTF(only_writes(depth), "%s: only writes", name);
        PRINTF(mask_update(depth), "%s: mask update", name);
    }

    test_exit();
    return 0;
}
