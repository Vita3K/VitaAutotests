// Checks what happens to depth and stencil when a scene has so many draws that libgxm splits it in
// more than one render before sceGxmEndScene(). The surfaces are 64 by 64 pixels, a linear A8B8G8R8
// color surface and a tiled S8D24 depth stencil surface with no stencil data, so the stencil value
// sits in the top byte of each depth word. Force load is disabled in every case.
//
// Each case fills the depth memory with 0x5A5A5A5A and runs one scene:
// 1. a clear to red, with no depth writes
// 2. a green rectangle from (16, 16) to (48, 48) at depth 0.25 that writes depth and stencil 0x42
// 3. a number of filler clears to white, each with its own fragment default uniform buffer, under the
//    region clip SCE_GXM_REGION_CLIP_ALL and with no depth writes. They fill the fragment ring. The clip
//    doesn't keep them out of this surface, so they draw white over all of it.
// 4. a blue rectangle over the whole surface at depth 0.5 with the depth test LESS and no depth writes
//
// Inside the rectangle, where the depth of step 2 is still there at step 4, the pixel keeps its color:
// green with no fillers, white with fillers. Where that depth is lost and the background depth of 1 is
// used, the pixel turns blue. With no fillers the scene is one render. With enough fillers the depth of
// step 2 has to go through memory to reach step 4.
//
// The cases are force store disabled and enabled, each with 0, 2000, 4000, 8000, 16000 and 32000
// fillers. For each case the test prints the scene result, how many depth words still hold
// 0x5A5A5A5A and how many changed, the first 4 distinct changed values in order of first appearance
// with how many words hold each, and the green, blue, white and other pixels inside and outside the
// rectangle.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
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
#define WHITE 0xFFFFFFFFu
#define STENCIL_REF 0x42
#define RECT_MIN 16
#define RECT_MAX 48
#define MAX_VALUES 4

static unsigned int *color_mem;
static unsigned int *depth_mem;
static SceGxmColorSurface color_surface;
static SceGxmDepthStencilSurface depth_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

// The changed depth word values of the last report, with how many words hold each
static unsigned int changed_values[MAX_VALUES];
static int changed_counts[MAX_VALUES];
static int changed_distinct;

static const struct {
    const char *name;
    SceGxmDepthStencilForceStoreMode store;
} stores[] = {
    { "store off", SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED },
    { "store on", SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED },
};

static const int filler_counts[] = { 0, 2000, 4000, 8000, 16000, 32000 };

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

// Makes the depth stencil surface again over the depth memory, with the force store mode of a case
static int setup_depth(SceGxmDepthStencilForceStoreMode store) {
    const int result = sceGxmDepthStencilSurfaceInit(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                                     SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, SIZE, depth_mem, NULL);
    if (result < 0)
        return result;
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth_surface, 1.0f);
    sceGxmDepthStencilSurfaceSetBackgroundStencil(&depth_surface, 0);
    sceGxmDepthStencilSurfaceSetForceLoadMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth_surface, store);
    return 0;
}

// Sets the depth test and depth writes, and a stencil test that always passes and replaces the
// stencil with STENCIL_REF or keeps it
static void depth_state(SceGxmDepthFunc func, SceGxmDepthWriteMode write, SceGxmStencilOp pass) {
    sceGxmSetFrontDepthFunc(render_context, func);
    sceGxmSetBackDepthFunc(render_context, func);
    sceGxmSetFrontDepthWriteEnable(render_context, write);
    sceGxmSetBackDepthWriteEnable(render_context, write);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                              SCE_GXM_STENCIL_OP_KEEP, pass, 0xFF, 0xFF);
    sceGxmSetBackStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                             SCE_GXM_STENCIL_OP_KEEP, pass, 0xFF, 0xFF);
    sceGxmSetFrontStencilRef(render_context, STENCIL_REF);
    sceGxmSetBackStencilRef(render_context, STENCIL_REF);
}

// Draws the scene of the header with fillers filler clears and returns its result. A scene that
// fails to begin is not ended.
static int scene(int fillers) {
    const int begun = render_begin_surface(target, NULL, &color_surface, &depth_surface, SIZE, SIZE);
    if (begun < 0)
        return begun;
    // The clear comes before the depth writes, so only the rectangle writes depth and stencil
    render_clear(RED);
    depth_state(SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_WRITE_ENABLED, SCE_GXM_STENCIL_OP_REPLACE);
    render_rect(program, RECT_MIN, RECT_MIN, RECT_MAX, RECT_MAX, 0.25f, GREEN);
    depth_state(SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_WRITE_DISABLED, SCE_GXM_STENCIL_OP_KEEP);
    sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_ALL, 0, 0, SIZE - 1, SIZE - 1);
    for (int i = 0; i < fillers; i++)
        render_clear(WHITE);
    // The clip sceGxmBeginScene() sets, which draws over the whole surface
    sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, SIZE - 1, SIZE - 1);
    depth_state(SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_DEPTH_WRITE_DISABLED, SCE_GXM_STENCIL_OP_KEEP);
    render_rect(program, 0, 0, SIZE, SIZE, 0.5f, BLUE);
    return render_end_surface();
}

// Remembers a changed depth word value, or adds one to its count. Values after the first 4 are not kept.
static void note_changed(unsigned int word) {
    for (int i = 0; i < changed_distinct; i++) {
        if (changed_values[i] == word) {
            changed_counts[i]++;
            return;
        }
    }
    if (changed_distinct < MAX_VALUES) {
        changed_values[changed_distinct] = word;
        changed_counts[changed_distinct] = 1;
        changed_distinct++;
    }
}

// Reads the depth words back and prints how many are unchanged and changed, and the changed values
static void report_depth(const char *name) {
    volatile unsigned int *words = depth_mem;
    int unchanged = 0, changed = 0;
    changed_distinct = 0;
    for (int i = 0; i < PIXELS; i++) {
        const unsigned int word = words[i];
        if (word == FILL_WORD) {
            unchanged++;
        } else {
            changed++;
            note_changed(word);
        }
    }
    PRINTF(unchanged, "%s: depth words unchanged", name);
    PRINTF(changed, "%s: depth words changed", name);
    for (int i = 0; i < changed_distinct; i++) {
        PRINTF(changed_values[i], "%s: depth value %d", name, i + 1);
        PRINTF(changed_counts[i], "%s: words with depth value %d", name, i + 1);
    }
}

// Counts the color pixels inside or outside the rectangle by value and prints the counts
static void report_colors(const char *name, int inside) {
    volatile unsigned int *pixels = color_mem;
    int green = 0, blue = 0, white = 0, other = 0;
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            const int in_rect = x >= RECT_MIN && x < RECT_MAX && y >= RECT_MIN && y < RECT_MAX;
            if (in_rect != inside)
                continue;
            const unsigned int pixel = pixels[y * SIZE + x];
            if (pixel == GREEN)
                green++;
            else if (pixel == BLUE)
                blue++;
            else if (pixel == WHITE)
                white++;
            else
                other++;
        }
    }
    const char *where = inside ? "inside" : "outside";
    PRINTF(green, "%s: green pixels %s the rectangle", name, where);
    PRINTF(blue, "%s: blue pixels %s the rectangle", name, where);
    PRINTF(white, "%s: white pixels %s the rectangle", name, where);
    PRINTF(other, "%s: other pixels %s the rectangle", name, where);
}

// Runs one case: fills the color and depth memory, runs the scene, then the reports. The color fill
// counts as other pixels, so a pixel the scene didn't write shows.
static void run_case(const char *store_name, SceGxmDepthStencilForceStoreMode store, int fillers) {
    char name[48];
    sceClibSnprintf(name, sizeof(name), "%s, %d fillers", store_name, fillers);
    fill_words(color_mem, PIXELS, FILL_WORD);
    fill_words(depth_mem, BLOCK_WORDS, FILL_WORD);
    const int setup = setup_depth(store);
    PRINTF(setup, "%s: set up the depth surface", name);
    if (setup < 0)
        return;
    PRINTF(scene(fillers), "%s: scene", name);
    report_depth(name);
    report_colors(name, 1);
    report_colors(name, 0);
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
    for (int s = 0; s < (int)(sizeof(stores) / sizeof(stores[0])); s++)
        for (int f = 0; f < (int)(sizeof(filler_counts) / sizeof(filler_counts[0])); f++)
            run_case(stores[s].name, stores[s].store, filler_counts[f]);
    test_exit();
    return 0;
}
