// Checks the depth and stencil words that the GPU stores to memory for a green rectangle, and the colors
// that a second scene draws over them. The depth stencil surface is S8D24 and linear, 64 by 64 samples
// with a stride of 64 words, with its depth data at the base of a 64 KiB block and no stencil data, so
// the stencil value sits in the top byte of each word. Each case fills the block with 0x5A5A5A5A, runs a
// first scene that writes depth and stencil, reads the words back, then runs a second scene that tests
// against the depth the first one left. The first scene clears to red with no depth writes, then draws a
// green rectangle from (16, 16) to (48, 48) at depth 0.25 that writes depth and stencil 0x42. The second
// scene draws a blue rectangle over the whole surface at depth 0.5 with the depth test LESS and no depth
// writes. Where it reads the background depth of 1 it draws blue, where it reads the 0.25 of the
// rectangle it keeps green, and the 0x5A5A5A5A words read as a depth of about 0.35 keep red. The cases
// are force load off and on, both with force store on:
// - "load off store on"
// - "load on store on"
// For each case the test prints how many of the 1024 depth words under the rectangle hold the depth and
// stencil it wrote, and how many color pixels after the second scene are green, blue and other.
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define PIXELS (SIZE * SIZE)
#define BLOCK_SIZE (64 * 1024)
#define BLOCK_WORDS (BLOCK_SIZE / 4)
#define FILL_WORD 0x5A5A5A5Au
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u
#define STENCIL_REF 0x42
#define RECT_START 16
#define RECT_END 48
// The depth and stencil word that the green rectangle writes
#define RECT_WORD 0x42400000u

static unsigned int *color_mem;
static unsigned int *depth_mem;
static SceGxmColorSurface color_surface;
static SceGxmDepthStencilSurface depth_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

static const struct {
    const char *name;
    SceGxmDepthStencilForceLoadMode load;
    SceGxmDepthStencilForceStoreMode store;
} cases[] = {
    { "load off store on", SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED },
    { "load on store on", SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED },
};

// Stores value into count words from mem, one volatile store each
static void fill_words(unsigned int *mem, int count, unsigned int value) {
    volatile unsigned int *words = mem;
    for (int i = 0; i < count; i++)
        words[i] = value;
}

// Makes the color surface over its memory, and the render target, and prints each step
static void setup_surfaces(void) {
    int error = 0;
    color_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the color memory", error);
    depth_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_SIZE, &error);
    PRINT("allocate the depth memory", error);
    if (color_mem == NULL || depth_mem == NULL)
        test_exit();
    const int init = sceGxmColorSurfaceInit(&color_surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE,
                                            SIZE, SIZE, color_mem);
    PRINT("set up the color surface", init);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    if (init < 0 || created < 0)
        test_exit();
}

// Makes the depth stencil surface again over the depth memory, with the force modes of a case
static int setup_depth(SceGxmDepthStencilForceLoadMode load, SceGxmDepthStencilForceStoreMode store) {
    const int result = sceGxmDepthStencilSurfaceInit(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                                     SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, SIZE, depth_mem, NULL);
    if (result < 0)
        return result;
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth_surface, 1.0f);
    sceGxmDepthStencilSurfaceSetBackgroundStencil(&depth_surface, 0);
    sceGxmDepthStencilSurfaceSetForceLoadMode(&depth_surface, load);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth_surface, store);
    return 0;
}

// Sets the depth and stencil state of the first scene, which writes depth and stencil
static void first_scene_state(void) {
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                              SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    sceGxmSetBackStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                             SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
    sceGxmSetFrontStencilRef(render_context, STENCIL_REF);
    sceGxmSetBackStencilRef(render_context, STENCIL_REF);
}

// Draws the first scene and returns its result. A scene that fails to begin is not ended.
static int first_scene(void) {
    const int begun = render_begin_surface(target, NULL, &color_surface, &depth_surface, SIZE, SIZE);
    if (begun < 0)
        return begun;
    // The clear comes before the depth writes, so only the rectangle writes depth and stencil
    render_clear(RED);
    first_scene_state();
    render_rect(program, RECT_START, RECT_START, RECT_END, RECT_END, 0.25f, GREEN);
    return render_end_surface();
}

// Draws the second scene, which tests against the depth of the first, and returns its result
static int second_scene(void) {
    const int begun = render_begin_surface(target, NULL, &color_surface, &depth_surface, SIZE, SIZE);
    if (begun < 0)
        return begun;
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_LESS);
    sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_LESS);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                              SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
    sceGxmSetBackStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                             SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
    render_rect(program, 0, 0, SIZE, SIZE, 0.5f, BLUE);
    return render_end_surface();
}

// Counts the depth words under the rectangle that hold the value it wrote, and prints the count
static void report_depth(const char *name) {
    volatile unsigned int *words = depth_mem;
    int written = 0;
    for (int y = RECT_START; y < RECT_END; y++)
        for (int x = RECT_START; x < RECT_END; x++)
            if (words[y * SIZE + x] == RECT_WORD)
                written++;
    PRINTF(written, "%s: rectangle depth words holding its value", name);
}

// Counts the color pixels by value and prints the green, blue and other counts
static void report_colors(const char *name) {
    volatile unsigned int *pixels = color_mem;
    int green = 0, blue = 0, other = 0;
    for (int i = 0; i < PIXELS; i++) {
        const unsigned int pixel = pixels[i];
        if (pixel == GREEN)
            green++;
        else if (pixel == BLUE)
            blue++;
        else
            other++;
    }
    PRINTF(green, "%s: green pixels after the second scene", name);
    PRINTF(blue, "%s: blue pixels after the second scene", name);
    PRINTF(other, "%s: other pixels after the second scene", name);
}

// Runs one case: fills the depth memory, both scenes, then the reports
static void run_case(const char *name, SceGxmDepthStencilForceLoadMode load,
                     SceGxmDepthStencilForceStoreMode store) {
    fill_words(depth_mem, BLOCK_WORDS, FILL_WORD);
    const int setup = setup_depth(load, store);
    PRINTF(setup, "%s: set up the depth surface", name);
    if (setup < 0)
        return;
    PRINTF(first_scene(), "%s: first scene", name);
    report_depth(name);
    PRINTF(second_scene(), "%s: second scene", name);
    report_colors(name);
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    setup_surfaces();
    program = render_color_program(NULL);
    PRINT("create the color program", program == NULL ? -1 : 0);
    if (program == NULL)
        test_exit();
    for (int i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); i++)
        run_case(cases[i].name, cases[i].load, cases[i].store);
    test_exit();
    return 0;
}
