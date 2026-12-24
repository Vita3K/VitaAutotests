// Checks that depth and stencil a scene stores to memory stay there until something else writes to the same memory,
// whatever later scenes do with the surface. The CPU only reads the memory after the last scene of each case.
//
// The surfaces are linear, 64 by 64 pixels with a stride of 64. The depth stencil surfaces are S8D24, with the stencil
// in the top byte of each word, or DF32_S8, with the stencil in memory of its own. The color surface of the scenes is
// A8B8G8R8. Each case uses new USER_RW_UNCACHE memory, filled with 0x5A bytes before its first scene.
//
// A storing scene has force store on and force load off. It draws a rectangle over the whole surface at depth 0.75
// with stencil 0x21, and then one from (16, 16) to (48, 48) at depth 0.25 with stencil 0x42. Every draw has the depth
// test ALWAYS, depth writes on, and a stencil test that always passes and replaces the stencil.
// The cases, each with S8D24 and DF32_S8:
// - "store": a storing scene
// - "store, then no store": after it, a scene with force store and force load off draws a rectangle over the whole
//   surface at depth 0.5 with stencil 0x11
// - "store, then load and no store": the same with force load on
// - "store, then store another": the same with force load off, force store on and another surface
// - "no store, then store": the scene of "store, then no store" comes first
// - "store, then color": after the storing scene, a scene clears a color surface in the memory of the depth to 0
// - "color, then store": the scenes the other way around
// The test prints how many depths and stencils in memory, of the surface the first storing scene used, have the values
// of the large and the small rectangle.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define PIXELS (SIZE * SIZE)
#define SURFACE_BYTES (PIXELS * 4)
#define FILL_WORD 0x5A5A5A5Au
#define WHITE 0xFFFFFFFFu
#define RECT_START 16
#define RECT_END 48

// The surfaces in the memory of a case, one after the other
enum { COLOR, DEPTH, STENCIL, OTHER_DEPTH, OTHER_STENCIL, SURFACE_COUNT };

typedef enum { NONE, STORE, NO_STORE, LOAD_NO_STORE, STORE_OTHER, COLOR_OVER } scene_kind;

static const struct {
    const char *name;
    scene_kind first, second;
} cases[] = {
    { "store", STORE, NONE },
    { "store, then no store", STORE, NO_STORE },
    { "store, then load and no store", STORE, LOAD_NO_STORE },
    { "store, then store another", STORE, STORE_OTHER },
    { "no store, then store", NO_STORE, STORE },
    { "store, then color", STORE, COLOR_OVER },
    { "color, then store", COLOR_OVER, STORE },
};

static const struct {
    const char *name;
    SceGxmDepthStencilFormat format;
    unsigned int large, small;
} formats[] = {
    { "S8D24", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, 0x21C00000, 0x42400000 },
    { "DF32_S8", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8, 0x3F400000, 0x3E800000 },
};

#define CASE_COUNT (int)(sizeof(cases) / sizeof(cases[0]))
#define FORMAT_COUNT (int)(sizeof(formats) / sizeof(formats[0]))
#define CASE_BYTES (SURFACE_COUNT * SURFACE_BYTES)

// The memory of the current case
static volatile unsigned char *memory;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

static volatile unsigned int *surface_words(int surface) {
    return (volatile unsigned int *)(memory + surface * SURFACE_BYTES);
}

static int init_color(SceGxmColorSurface *surface, int place) {
    return sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                  SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE,
                                  SIZE, (void *)surface_words(place));
}

// Draws a rectangle that writes depth and stencil
static void draw_depth(int start, int end, float depth, unsigned int stencil) {
    sceGxmSetFrontStencilRef(render_context, stencil);
    render_rect(program, start, start, end, end, depth, WHITE);
}

// Runs one scene and waits for it. Returns the first error or 0.
static int run_scene(scene_kind kind, SceGxmDepthStencilFormat format) {
    SceGxmColorSurface color;
    SceGxmDepthStencilSurface depth;
    int error = init_color(&color, kind == COLOR_OVER ? DEPTH : COLOR);
    if (error < 0)
        return error;
    if (kind == COLOR_OVER) {
        error = render_begin_surface(target, NULL, &color, NULL, SIZE, SIZE);
        if (error < 0)
            return error;
        render_clear(0);
        return render_end_surface();
    }

    const int other = kind == STORE_OTHER ? OTHER_DEPTH - DEPTH : 0;
    void *stencil = format == SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24 ? NULL : (void *)surface_words(STENCIL + other);
    error = sceGxmDepthStencilSurfaceInit(&depth, format, SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE,
                                          (void *)surface_words(DEPTH + other), stencil);
    if (error < 0)
        return error;
    if (kind == STORE || kind == STORE_OTHER)
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    if (kind == LOAD_NO_STORE)
        sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);

    error = render_begin_surface(target, NULL, &color, &depth, SIZE, SIZE);
    if (error < 0)
        return error;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_REPLACE,
                              SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    if (kind == STORE) {
        draw_depth(0, SIZE, 0.75f, 0x21);
        draw_depth(RECT_START, RECT_END, 0.25f, 0x42);
    } else {
        draw_depth(0, SIZE, 0.5f, 0x11);
    }
    return render_end_surface();
}

static void run_case(int index, int format, volatile unsigned char *case_memory) {
    memory = case_memory;
    for (int i = 0; i < SURFACE_COUNT * PIXELS; i++)
        surface_words(0)[i] = FILL_WORD;
    int error = run_scene(cases[index].first, formats[format].format);
    if (error == 0 && cases[index].second != NONE)
        error = run_scene(cases[index].second, formats[format].format);
    PRINTF(error, "%s, %s: scenes", formats[format].name, cases[index].name);
    if (error < 0)
        return;

    int large = 0, small = 0;
    for (int i = 0; i < PIXELS; i++) {
        const unsigned int word = surface_words(DEPTH)[i];
        large += word == formats[format].large;
        small += word == formats[format].small;
    }
    PRINTF(large, "%s, %s: depths of the large rectangle", formats[format].name, cases[index].name);
    PRINTF(small, "%s, %s: depths of the small rectangle", formats[format].name, cases[index].name);
    if (formats[format].format == SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24)
        return;

    large = small = 0;
    for (int i = 0; i < PIXELS; i++) {
        const unsigned char stencil = memory[STENCIL * SURFACE_BYTES + i];
        large += stencil == 0x21;
        small += stencil == 0x42;
    }
    PRINTF(large, "%s, %s: stencils of the large rectangle", formats[format].name, cases[index].name);
    PRINTF(small, "%s, %s: stencils of the small rectangle", formats[format].name, cases[index].name);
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
