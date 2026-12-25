// Checks which depth and stencil a scene with force load starts with, after a scene stored them and something else
// used the surface or its memory. It always starts with what is in memory at that time.
//
// The surfaces are linear, 64 by 64 pixels with a stride of 64. The depth stencil surfaces are S8D24, with the stencil
// in the top byte of each word, or DF32_S8, with the stencil in memory of its own. The color surfaces are A8B8G8R8.
// Each case uses new USER_RW_UNCACHE memory, filled with zeros before its first scene.
//
// The storing scene has force store on and force load off. It draws a rectangle over the whole surface at depth 0.75
// with stencil 0x21, and then one from (16, 16) to (48, 48) at depth 0.25 with stencil 0x42. The other scenes that
// draw do it at depth 0.5 with stencil 0x11, over the whole surface unless a case says otherwise. Every draw has the
// depth test ALWAYS, depth writes on, and a stencil test that always passes and replaces the stencil. A fill writes
// depth 0.625 and, where it writes the stencil, 0x63.
// What happens after the storing scene, each with S8D24 and DF32_S8:
// - "nothing"
// - "CPU read": the CPU reads one word of the depth and of the stencil
// - "CPU fill": the CPU fills the depth and the stencil
// - "CPU read and half fill": the CPU reads as above, then fills the top half of both
// - "CPU fill only": the same as "CPU fill", without the storing scene
// - "transfer": a transfer fills the memory of the depth, and with it the stencil of S8D24
// - "color": a scene on a color surface in the memory of the depth fills it the same way
// - "no store": a scene with force load and force store off
// - "load and no store": a scene with force load on and force store off
// - "load and store": a scene with both on, which draws from (0, 0) to (16, 16)
// - "other depth": a scene with force store on, on another depth surface with the same stencil memory
// - "transfer in the loading scene": like "transfer", but each of the two scenes below does it, after it began and
//   before its first draw. It first calls sceGxmMidSceneFlush with a notification and waits for that. The storing
//   scene runs again before the second one.
// - "CPU read and fill in the loading scene": the same with "CPU fill", and the CPU reads as above after each storing
//   scene
// Then two scenes with force load on and force store off draw over the whole surface, once for each value above and
// each in another color. In the first the depth test is EQUAL and in the second the stencil test. The test prints how
// many pixels have the color of each value.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define PIXELS (SIZE * SIZE)
#define SURFACE_BYTES (PIXELS * 4)
#define WHITE 0xFFFFFFFFu
#define RECT_START 16
#define RECT_END 48

// The surfaces in the memory of a case, one after the other
enum { COLOR, DEPTH, STENCIL, OTHER_DEPTH, DEPTH_RESULT, STENCIL_RESULT, SURFACE_COUNT };

typedef enum {
    NOTHING,
    CPU_READ,
    CPU_FILL,
    CPU_READ_HALF_FILL,
    CPU_FILL_ONLY,
    TRANSFER,
    COLOR_OVER,
    NO_STORE,
    LOAD_NO_STORE,
    LOAD_STORE,
    OTHER_SURFACE,
    TRANSFER_IN_SCENE,
    CPU_FILL_IN_SCENE,
    CASE_COUNT
} change_kind;

static const char *const case_names[CASE_COUNT] = {
    "nothing", "CPU read", "CPU fill",          "CPU read and half fill", "CPU fill only", "transfer",
    "color",   "no store", "load and no store", "load and store",         "other depth",
    "transfer in the loading scene", "CPU read and fill in the loading scene",
};

static const struct {
    const char *name;
    SceGxmDepthStencilFormat format;
    unsigned int filled;
} formats[] = {
    { "S8D24", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, 0x63A00000 },
    { "DF32_S8", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8, 0x3F200000 },
};

// The values the memory can have, and the color of the pixels where a scene starts with them
static const struct {
    const char *name;
    float depth;
    unsigned int stencil;
    unsigned int color;
} values[] = {
    { "0.75 or 0x21", 0.75f, 0x21, 0xFF0000FF },
    { "0.25 or 0x42", 0.25f, 0x42, 0xFF00FF00 },
    { "0.5 or 0x11", 0.5f, 0x11, 0xFFFF0000 },
    { "0.625 or 0x63", 0.625f, 0x63, 0xFF00FFFF },
};

#define FORMAT_COUNT (int)(sizeof(formats) / sizeof(formats[0]))
#define VALUE_COUNT (int)(sizeof(values) / sizeof(values[0]))
#define CASE_BYTES (SURFACE_COUNT * SURFACE_BYTES)

// The memory of the current case
static volatile unsigned char *memory;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

static volatile unsigned int *surface_words(int surface) {
    return (volatile unsigned int *)(memory + surface * SURFACE_BYTES);
}

// Starts a scene on the color surface at color, and the depth surface at depth unless that is COLOR
static int begin_scene(int color_place, int depth_place, SceGxmDepthStencilFormat format, int load, int store) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                       SIZE, (void *)surface_words(color_place));
    if (error < 0)
        return error;
    if (depth_place == COLOR)
        return render_begin_surface(target, NULL, &color, NULL, SIZE, SIZE);

    void *stencil = format == SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24 ? NULL : (void *)surface_words(STENCIL);
    error = sceGxmDepthStencilSurfaceInit(&depth, format, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE,
                                          (void *)surface_words(depth_place), stencil);
    if (error < 0)
        return error;
    if (load)
        sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    if (store)
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    return render_begin_surface(target, NULL, &color, &depth, SIZE, SIZE);
}

// Draws a rectangle that writes depth and stencil
static void draw_depth(int start, int end, float depth, unsigned int stencil) {
    sceGxmSetFrontStencilRef(render_context, stencil);
    render_rect(program, start, start, end, end, depth, WHITE);
}

// Runs a scene that writes depth and stencil and waits for it. first is for the storing scene of the cases.
static int run_scene(int first, int depth_place, SceGxmDepthStencilFormat format, int load, int store, int end) {
    const int error = begin_scene(COLOR, depth_place, format, load, store);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                              SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    if (first) {
        draw_depth(0, SIZE, 0.75f, 0x21);
        draw_depth(RECT_START, RECT_END, 0.25f, 0x42);
    } else {
        draw_depth(0, end, 0.5f, 0x11);
    }
    return render_end_surface();
}

static void cpu_read(void) {
    (void)surface_words(DEPTH)[0];
    (void)surface_words(STENCIL)[0];
}

// Fills the first rows of the depth and the stencil
static void cpu_fill(int rows, unsigned int word) {
    for (int i = 0; i < rows * SIZE; i++)
        surface_words(DEPTH)[i] = word;
    for (int i = 0; i < rows * SIZE; i++)
        memory[STENCIL * SURFACE_BYTES + i] = 0x63;
}

static int transfer_fill(unsigned int filled) {
    const int error = sceGxmTransferFill(filled, SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR, (void *)surface_words(DEPTH), 0,
                                         0, SIZE, SIZE, SIZE * 4, NULL, 0, NULL);
    return error < 0 ? error : sceGxmTransferFinish();
}

static int fills_in_scene(change_kind kind) {
    return kind == TRANSFER_IN_SCENE || kind == CPU_FILL_IN_SCENE;
}

// Fills the depth after the scene began, once what it has so far was processed
static int fill_in_scene(change_kind kind, unsigned int filled) {
    static unsigned int flushes = 0;
    SceGxmNotification flushed = { sceGxmGetNotificationRegion(), ++flushes };
    int error = sceGxmMidSceneFlush(render_context, 0, NULL, &flushed);
    if (error == 0)
        error = sceGxmNotificationWait(&flushed);
    if (error < 0)
        return error;
    if (kind == TRANSFER_IN_SCENE)
        return transfer_fill(filled);
    cpu_fill(SIZE, filled);
    return 0;
}

// Does what the case is about. Returns the first error or 0.
static int change(change_kind kind, SceGxmDepthStencilFormat format, unsigned int filled) {
    int error = 0;
    switch (kind) {
    case CPU_READ:
    case CPU_FILL_IN_SCENE:
        cpu_read();
        break;
    case CPU_FILL:
    case CPU_FILL_ONLY:
        cpu_fill(SIZE, filled);
        break;
    case CPU_READ_HALF_FILL:
        cpu_read();
        cpu_fill(SIZE / 2, filled);
        break;
    case TRANSFER:
        error = transfer_fill(filled);
        break;
    case COLOR_OVER:
        error = begin_scene(DEPTH, COLOR, format, 0, 0);
        if (error < 0)
            break;
        render_clear(filled);
        error = render_end_surface();
        break;
    case NO_STORE:
        error = run_scene(0, DEPTH, format, 0, 0, SIZE);
        break;
    case LOAD_NO_STORE:
        error = run_scene(0, DEPTH, format, 1, 0, SIZE);
        break;
    case LOAD_STORE:
        error = run_scene(0, DEPTH, format, 1, 1, RECT_START);
        break;
    case OTHER_SURFACE:
        error = run_scene(0, OTHER_DEPTH, format, 0, 1, SIZE);
        break;
    default:
        break;
    }
    return error;
}

// Draws each value in its color, where the depth or the stencil a scene loads is equal to it
static int draw_loaded(int result, change_kind kind, SceGxmDepthStencilFormat format, unsigned int filled) {
    int error = begin_scene(result, DEPTH, format, 1, 0);
    if (error < 0)
        return error;
    if (fills_in_scene(kind))
        error = fill_in_scene(kind, filled);
    if (error < 0) {
        render_end_surface();
        return error;
    }
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetFrontDepthFunc(render_context,
                            result == DEPTH_RESULT ? SCE_GXM_DEPTH_FUNC_EQUAL : SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontStencilFunc(render_context,
                              result == STENCIL_RESULT ? SCE_GXM_STENCIL_FUNC_EQUAL : SCE_GXM_STENCIL_FUNC_ALWAYS,
                              SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
    for (int i = 0; i < VALUE_COUNT; i++) {
        sceGxmSetFrontStencilRef(render_context, values[i].stencil);
        render_rect(program, 0, 0, SIZE, SIZE, values[i].depth, values[i].color);
    }
    return render_end_surface();
}

static void run_case(change_kind kind, int format, volatile unsigned char *case_memory) {
    const SceGxmDepthStencilFormat depth_format = formats[format].format;
    memory = case_memory;
    for (int i = 0; i < SURFACE_COUNT * PIXELS; i++)
        surface_words(0)[i] = 0;
    int error = kind == CPU_FILL_ONLY ? 0 : run_scene(1, DEPTH, depth_format, 0, 1, SIZE);
    if (error == 0)
        error = change(kind, depth_format, formats[format].filled);
    if (error == 0)
        error = draw_loaded(DEPTH_RESULT, kind, depth_format, formats[format].filled);
    // The first loading scene filled the memory
    if (error == 0 && fills_in_scene(kind))
        error = run_scene(1, DEPTH, depth_format, 0, 1, SIZE);
    if (error == 0 && fills_in_scene(kind))
        error = change(kind, depth_format, formats[format].filled);
    if (error == 0)
        error = draw_loaded(STENCIL_RESULT, kind, depth_format, formats[format].filled);
    PRINTF(error, "%s, %s: scenes", formats[format].name, case_names[kind]);
    if (error < 0)
        return;

    for (int value = 0; value < VALUE_COUNT; value++) {
        int depths = 0, stencils = 0;
        for (int i = 0; i < PIXELS; i++) {
            depths += surface_words(DEPTH_RESULT)[i] == values[value].color;
            stencils += surface_words(STENCIL_RESULT)[i] == values[value].color;
        }
        if (depths != 0 || stencils != 0)
            PRINTF(depths << 16 | stencils, "%s, %s: depths and stencils of %s", formats[format].name, case_names[kind],
                   values[value].name);
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    int error = 0;
    volatile unsigned char *block =
        render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, FORMAT_COUNT * CASE_COUNT * CASE_BYTES, &error);
    PRINT("allocate the memory", error);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    program = render_color_program(NULL);
    PRINT("create the color program", program == NULL ? -1 : 0);
    if (block == NULL || created < 0 || program == NULL)
        test_exit();

    for (int format = 0; format < FORMAT_COUNT; format++)
        for (int i = 0; i < CASE_COUNT; i++)
            run_case(i, format, block + (format * CASE_COUNT + i) * CASE_BYTES);
    test_exit();
    return 0;
}
