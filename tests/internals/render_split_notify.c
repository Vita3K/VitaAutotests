// Checks the fragment notification of a scene that libgxm splits into more than one render: whether
// every pixel and every depth word of the last render is in memory when the notification arrives,
// and whether the GPU writes anything after it. The surfaces are 64 by 64 pixels, a linear A8B8G8R8
// color surface and a tiled S8D24 depth stencil surface with no stencil data, each at the base of its
// own 64 KiB USER_RW_UNCACHE block, with a render target of 64 by 64. The depth stencil surface has
// force load disabled, a background depth of 1 and a background stencil of 0.
//
// Each case runs the same scene twice, and before each one fills both blocks with 0x5A5A5A5A.
// The scene:
// 1. a clear to red, with no depth writes
// 2. a green rectangle from (16, 16) to (48, 48) at depth 0.25 with the depth test ALWAYS and depth
//    writes on, and a stencil test that always passes and replaces the stencil with 0x42
// 3. a number of filler clears to white with no depth writes, each with its own fragment default
//    uniform buffer, under the region clip SCE_GXM_REGION_CLIP_ALL, which still draws them
// 4. a blue rectangle over the whole surface at depth 0.5 with the depth test LESS and no depth writes
// The scene ends with a fragment notification, with the value 2n - 1 for the first scene of case n
// and 2n for the second, and the test waits for it. Where the depth of step 2 is still there at
// step 4, the pixel stays white or green, and the rest turns blue.
//
// After the wait of the first scene, the test counts the blue, white, green and other pixels and the
// changed depth words, then calls sceGxmFinish(). After the wait of the second scene, the CPU writes
// a pattern with the word index in the low bits to every word of both surfaces right away, then
// calls sceGxmFinish(). It prints the results of each scene, the counts and the notification value
// of the first, and how many words of each surface still hold the pattern after the second.
// The cases are force store disabled and enabled, each with 0, 16000 and 32000 fillers.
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
#define PATTERN 0xA5000000u
#define RED 0xFF0000FFu
#define GREEN 0xFF00FF00u
#define BLUE 0xFFFF0000u
#define WHITE 0xFFFFFFFFu
#define STENCIL_REF 0x42
#define RECT_MIN 16
#define RECT_MAX 48

static unsigned int *color_mem;
static unsigned int *depth_mem;
static volatile unsigned int *notification_region;
static SceGxmColorSurface color_surface;
static SceGxmDepthStencilSurface depth_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

static const struct {
    const char *name;
    SceGxmDepthStencilForceStoreMode store;
} stores[] = {
    { "store off", SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED },
    { "store on", SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED },
};

static const int filler_counts[] = { 0, 16000, 32000 };

static void fill_words(unsigned int *mem, int count, unsigned int value) {
    volatile unsigned int *words = mem;
    for (int i = 0; i < count; i++)
        words[i] = value;
}

static void fill_pattern(unsigned int *mem, int count) {
    volatile unsigned int *words = mem;
    for (int i = 0; i < count; i++)
        words[i] = PATTERN | (unsigned int)i;
}

static int count_pattern(const unsigned int *mem, int count) {
    const volatile unsigned int *words = mem;
    int kept = 0;
    for (int i = 0; i < count; i++)
        kept += words[i] == (PATTERN | (unsigned int)i);
    return kept;
}

static void setup(void) {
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
    program = render_color_program(NULL);
    PRINT("create the color program", program == NULL ? -1 : 0);
    notification_region = sceGxmGetNotificationRegion();
    if (init < 0 || created < 0 || program == NULL)
        test_exit();
}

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

// What run_case() reads right after the wait, printed only after the pattern and the finish
typedef struct counts {
    int blue, white, green, other, depth_changed;
} counts;

static counts count_now(void) {
    const volatile unsigned int *pixels = color_mem;
    const volatile unsigned int *depth = depth_mem;
    counts c = { 0, 0, 0, 0, 0 };
    for (int i = 0; i < PIXELS; i++) {
        const unsigned int pixel = pixels[i];
        if (pixel == BLUE)
            c.blue++;
        else if (pixel == WHITE)
            c.white++;
        else if (pixel == GREEN)
            c.green++;
        else
            c.other++;
        c.depth_changed += depth[i] != FILL_WORD;
    }
    return c;
}

// The results of one scene, kept until the reads are done, since a print takes long enough for the
// GPU to end the scene
typedef struct scene_results {
    int begin, end, wait;
} scene_results;

// Fills both blocks, then runs the scene of the header and waits for its notification with value
// number. A scene that failed to begin or end sends no notification, so the wait then takes the error.
static scene_results run_scene(unsigned int number, int fillers) {
    fill_words(color_mem, BLOCK_WORDS, FILL_WORD);
    fill_words(depth_mem, BLOCK_WORDS, FILL_WORD);
    notification_region[0] = 0;
    SceGxmNotification notification = { notification_region, number };
    scene_results r;
    r.begin = render_begin_surface(target, NULL, &color_surface, &depth_surface, SIZE, SIZE);
    r.end = r.begin;
    r.wait = r.begin;
    if (r.begin < 0)
        return r;
    render_clear(RED);
    depth_state(SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_WRITE_ENABLED, SCE_GXM_STENCIL_OP_REPLACE);
    render_rect(program, RECT_MIN, RECT_MIN, RECT_MAX, RECT_MAX, 0.25f, GREEN);
    depth_state(SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_WRITE_DISABLED, SCE_GXM_STENCIL_OP_KEEP);
    sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_ALL, 0, 0, SIZE - 1, SIZE - 1);
    for (int i = 0; i < fillers; i++)
        render_clear(WHITE);
    sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, SIZE - 1, SIZE - 1);
    depth_state(SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_DEPTH_WRITE_DISABLED, SCE_GXM_STENCIL_OP_KEEP);
    render_rect(program, 0, 0, SIZE, SIZE, 0.5f, BLUE);
    r.end = sceGxmEndScene(render_context, NULL, &notification);
    r.wait = r.end < 0 ? r.end : sceGxmNotificationWait(&notification);
    return r;
}

static void print_scene(const char *name, const char *scene, scene_results r) {
    PRINTF(r.begin, "%s, %s: begin scene", name, scene);
    PRINTF(r.end, "%s, %s: end scene", name, scene);
    PRINTF(r.wait, "%s, %s: notification wait", name, scene);
}

static void run_case(int number, const char *store_name, SceGxmDepthStencilForceStoreMode store, int fillers) {
    char name[48];
    sceClibSnprintf(name, sizeof(name), "%s, %d fillers", store_name, fillers);
    const int init = setup_depth(store);
    PRINTF(init, "%s: set up the depth surface", name);
    if (init < 0)
        return;

    // The count scene reads the surfaces as soon as the wait returns
    const scene_results counted = run_scene(2 * number - 1, fillers);
    const counts now = count_now();
    const unsigned int value = notification_region[0];
    sceGxmFinish(render_context);

    // The pattern scene writes the pattern as soon as the wait returns, so any GPU write after the
    // notification shows
    const scene_results patterned = run_scene(2 * number, fillers);
    fill_pattern(color_mem, PIXELS);
    fill_pattern(depth_mem, PIXELS);
    sceGxmFinish(render_context);
    const int color_kept = count_pattern(color_mem, PIXELS);
    const int depth_kept = count_pattern(depth_mem, PIXELS);

    print_scene(name, "count scene", counted);
    PRINTF(now.blue, "%s: blue pixels at the notification", name);
    PRINTF(now.white, "%s: white pixels at the notification", name);
    PRINTF(now.green, "%s: green pixels at the notification", name);
    PRINTF(now.other, "%s: other pixels at the notification", name);
    PRINTF(now.depth_changed, "%s: changed depth words at the notification", name);
    PRINTF(value, "%s: notification value", name);
    print_scene(name, "pattern scene", patterned);
    PRINTF(color_kept, "%s: color words with the pattern after the finish", name);
    PRINTF(depth_kept, "%s: depth words with the pattern after the finish", name);
}

int main(void) {
    const int init = render_init();
    PRINT("set up rendering", init);
    if (init < 0)
        test_exit();
    setup();
    int number = 1;
    for (int s = 0; s < (int)(sizeof(stores) / sizeof(stores[0])); s++)
        for (int f = 0; f < (int)(sizeof(filler_counts) / sizeof(filler_counts[0])); f++)
            run_case(number++, stores[s].name, stores[s].store, filler_counts[f]);
    test_exit();
    return 0;
}
