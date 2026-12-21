// Checks which context state sceGxmBeginScene sets back and which carries over from one scene to the
// next on the same context, and whether the viewport and the region clip still apply to draws after a
// sceGxmMidSceneFlush() inside one scene. The color surface is A8B8G8R8, linear, 64 by 64 pixels with
// a stride of 64, at the base of a 16 KiB USER_RW_UNCACHE block. The depth stencil surface is S8D24,
// tiled, 64 by 64 with the stencil in the same words and no separate stencil data, a background
// stencil of 0 and a background depth of 1 unless said, in its own 16 KiB block. Both scenes of a case
// use these two surfaces and a render target of 64 by 64 with no valid region unless said.
//
// Before each scene every pixel gets the pattern word 0xA5000000 | i, where i is the pixel index.
// The draw of a scene is two rectangles at depth 0.5 that cover the square from (0, 0) to (size,
// size) between them, size 64 unless said: one over the left half of the square, and one over the
// right half with its left and right corners swapped, so the two face opposite ways. Both are green
// 0xFF00FF00.
//
// Scene 1 sets the background depth back to 1 and starts with render_begin_surface(), so it has the
// state common/render.h lists, then sets the region clip to none, the viewport transform on, and the
// front and back fragment programs on, which render_begin_surface() doesn't set. Then it sets the
// state of the case, draws and ends. Scene 2 starts with sceGxmBeginScene() directly, so nothing of
// render.h is set again, sets only the state the case says, draws with the same matrix from pixels of
// the surface to clip space as scene 1, and ends. A state that carries over makes scene 2 look like
// scene 1, and a state sceGxmBeginScene() sets back makes it look like the control. The two scene
// cases:
// - "control": scene 1 sets nothing more
// - "viewport": scene 1 sets the viewport to the top left quarter, offsets 16 and scales 16 and -16
//   for x and y, z offset 0 and z scale 1
// - "viewport disabled": scene 1 turns the viewport transform off
// - "viewport enabled again": scene 1 sets the top left quarter viewport, then turns the viewport
//   transform off. Scene 2 turns it back on. The full square means sceGxmBeginScene() set the values
//   back while the transform was off, the top left quarter means they stayed.
// - "region clip": scene 1 sets the region clip OUTSIDE (32, 0) to (63, 31), the top right tile,
//   which keeps only the draws inside that tile
// - "cull clockwise": scene 1 sets clockwise culling
// - "front depth func never": scene 1 sets the front depth func NEVER
// - "front stencil func never": scene 1 sets the front stencil func NEVER, ops KEEP, masks 0xFF
// - "front stencil equal": scene 1 sets the front stencil func EQUAL, ops KEEP, masks 0xFF, with the
//   front stencil ref 0 of render.h. This shows whether EQUAL with ref 0 passes on this surface.
// - "front stencil ref": scene 1 sets the front stencil func EQUAL with masks 0xFF and the front
//   stencil ref 1. Scene 2 sets the front stencil func EQUAL again, so the ref is the only stencil
//   state that can carry over.
// - "two sided": scene 1 turns two sided mode on and sets the back depth func NEVER. Scene 2 sets
//   the back depth func NEVER again, so only two sided mode can carry over.
// - "back depth func": the same scene 1. Scene 2 turns two sided mode on again, so only the back
//   depth func can carry over.
// - "two sided back depth func always": scene 1 turns two sided mode on with the back depth func
//   ALWAYS of render.h. Scene 2 turns two sided mode on again. The full square in scene 2 means
//   sceGxmBeginScene() doesn't set the back depth func to NEVER.
// - "front fragment program disabled": scene 1 turns the front fragment program off
// - "region clip set between scenes": scene 1 sets nothing more. After it ends, before scene 2
//   begins, the region clip is set OUTSIDE (32, 0) to (63, 31). sceGxmBeginScene() sets the region
//   clip back anyway, so this only shows that the set doesn't survive it.
// - "viewport set between scenes": the same with the top left quarter viewport
// - "cull clockwise set between scenes": the same with clockwise culling. The cull mode carries over,
//   so this is the case that shows whether a set outside a scene is kept: the left half missing in
//   scene 2 means it is kept, the full square means it is dropped.
// - "viewport depth": scene 1 sets nothing more, so its viewport has z offset 0 and z scale 1. After
//   it ends the background depth is set to 0.6, and scene 2 sets the front depth func LESS. A z
//   offset of 0 and a z scale of 1 in scene 2 put the draw at depth 0.5 and it passes, a z offset of
//   0.5 and a z scale of 0.5 put it at 0.75 and it fails.
// - "valid region": scene 1 sets nothing more. Scene 2 begins with a valid region of xMax 31 and
//   yMax 31 and draws the square of size 32, which a viewport over the render target puts over the
//   whole valid region, and one over the valid region puts over its top left quarter. Scene 1 leaves
//   the viewport over the render target, so a carried over viewport looks like the first.
// The mid scene flush cases are one scene each that starts like scene 1, sets the state, draws in
// green, calls sceGxmMidSceneFlush() with no flags, draws again in red 0xFF0000FF over the top quarter
// of the square only, rows 0 to 15, and ends. The green left below the red shows that the draw before
// the flush landed with the state:
// - "viewport across a mid scene flush": the top left quarter viewport
// - "region clip across a mid scene flush": the region clip OUTSIDE (32, 0) to (63, 31)
//
// The test first prints the result of each setup step and stops when one fails. For each scene of a
// case it prints the begin result and, when the scene began, the render result, then the counts of
// pixels that hold their pattern word and green, and when fewer than 16 pixels are green and at least
// one is, the index of the first green pixel. Then red too after a mid scene flush, the count of
// other values, and when any pixel holds another value the index and value of the first. Then a map
// of the 16 by 16 pixel blocks on one line, the block rows from the top separated by /, one character
// per block from the left, which is P for the pattern, G for green, R for red, X for other, or + when
// its pixels are mixed. A scene that doesn't begin skips the rest of its case. The mid scene flush
// cases print the flush result after the render result. Last the test prints the results of
// destroying the render target and freeing both blocks.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define PIXELS (SIZE * SIZE)
#define BLOCK_BYTES (16 * 1024)
#define MAP_BLOCK 16
#define MAP_SIZE (SIZE / MAP_BLOCK)
#define PATTERN_TAG 0xA5000000u
#define GREEN 0xFF00FF00u
#define RED 0xFF0000FFu
// The quarter viewport and the region clip box of the cases
#define QUARTER 16.0f
#define CLIP_X0 32
#define CLIP_Y0 0
#define CLIP_X1 63
#define CLIP_Y1 31
#define VALID_SIZE 32
// The background depth of the viewport depth case
#define LOW_BACKGROUND_DEPTH 0.6f
// The rows the red draw after a mid scene flush covers
#define RED_ROWS (SIZE / 4)
// Below this many green pixels the first one is printed
#define FEW_GREEN 16

typedef void (*state_fn)(void);

struct reset_case {
    const char *name;
    // Set in scene 1 before its draw, or NULL
    state_fn scene_1;
    // Set after scene 1 ends and before scene 2 begins, or NULL
    state_fn between;
    // Set in scene 2 before its draw, or NULL
    state_fn scene_2;
    // Whether scene 2 begins with the valid region and draws the square of size 32
    int valid_region;
};

// Maps pixels of the surface to clip space, as a row vector times it
static const float surface_matrix[16] = {
    2.0f / SIZE, 0, 0, 0, 0, -2.0f / SIZE, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1,
};

static const SceGxmValidRegion valid_region = { .xMax = VALID_SIZE - 1, .yMax = VALID_SIZE - 1 };

static void *color_mem, *depth_mem;
static volatile unsigned int *words;
static SceGxmColorSurface color_surface;
static SceGxmDepthStencilSurface depth_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *flat;

static unsigned int pattern(int index) {
    return PATTERN_TAG | (unsigned int)index;
}

static void fill_pattern(void) {
    for (int i = 0; i < PIXELS; i++)
        words[i] = pattern(i);
}

// Returns the class letter of the pixel at index
static char pixel_class(int index) {
    const unsigned int word = words[index];
    if (word == pattern(index))
        return 'P';
    if (word == GREEN)
        return 'G';
    if (word == RED)
        return 'R';
    return 'X';
}

static int count_class(char wanted) {
    int count = 0;
    for (int i = 0; i < PIXELS; i++) {
        if (pixel_class(i) == wanted)
            count++;
    }
    return count;
}

// Returns the class letter of the block at block column bx and block row by, or + when mixed
static char block_class(int bx, int by) {
    const int first = by * MAP_BLOCK * SIZE + bx * MAP_BLOCK;
    const char cls = pixel_class(first);
    for (int y = 0; y < MAP_BLOCK; y++) {
        for (int x = 0; x < MAP_BLOCK; x++) {
            if (pixel_class(first + y * SIZE + x) != cls)
                return '+';
        }
    }
    return cls;
}

// Prints the pixel counts and the block map of scene number scene of a case
static void report_pixels(const char *name, int scene, int with_red) {
    PRINTF(count_class('P'), "%s: scene %d P pixels", name, scene);
    const int green = count_class('G');
    PRINTF(green, "%s: scene %d G pixels", name, scene);
    for (int i = 0; i < PIXELS && green > 0 && green < FEW_GREEN; i++) {
        if (pixel_class(i) == 'G') {
            PRINTF(i, "%s: scene %d first G pixel index", name, scene);
            break;
        }
    }
    if (with_red)
        PRINTF(count_class('R'), "%s: scene %d R pixels", name, scene);
    const int other = count_class('X');
    PRINTF(other, "%s: scene %d X pixels", name, scene);
    for (int i = 0; i < PIXELS && other > 0; i++) {
        if (pixel_class(i) == 'X') {
            PRINTF(i, "%s: scene %d first X pixel index", name, scene);
            PRINTF(words[i], "%s: scene %d first X pixel value", name, scene);
            break;
        }
    }
    // The block rows from the top, each followed by a / except the last
    char map[MAP_SIZE * (MAP_SIZE + 1)];
    int pos = 0;
    for (int by = 0; by < MAP_SIZE; by++) {
        for (int bx = 0; bx < MAP_SIZE; bx++)
            map[pos++] = block_class(bx, by);
        map[pos++] = by + 1 < MAP_SIZE ? '/' : '\0';
    }
    char line[128];
    const int len = sceClibSnprintf(line, sizeof(line), "%s: scene %d map: %s\n", name, scene, map);
    test_output(line, len < (int)sizeof(line) ? len : (int)sizeof(line) - 1);
}

// Draws the square from (0, 0) to (size, size) as two rectangles that face opposite ways
static void draw_square(float size, unsigned int color) {
    render_rect(flat, 0.0f, 0.0f, size / 2, size, 0.5f, color);
    render_rect(flat, size, 0.0f, size / 2, size, 0.5f, color);
}

static void set_quarter_viewport(void) {
    sceGxmSetViewport(render_context, QUARTER, QUARTER, QUARTER, -QUARTER, 0.0f, 1.0f);
}

static void disable_viewport(void) {
    sceGxmSetViewportEnable(render_context, SCE_GXM_VIEWPORT_DISABLED);
}

static void set_quarter_viewport_then_disable(void) {
    set_quarter_viewport();
    disable_viewport();
}

static void enable_viewport(void) {
    sceGxmSetViewportEnable(render_context, SCE_GXM_VIEWPORT_ENABLED);
}

static void set_low_background_depth(void) {
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth_surface, LOW_BACKGROUND_DEPTH);
}

static void set_front_depth_less(void) {
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_LESS);
}

static void set_region_clip(void) {
    sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_OUTSIDE, CLIP_X0, CLIP_Y0, CLIP_X1, CLIP_Y1);
}

static void set_cull_clockwise(void) {
    sceGxmSetCullMode(render_context, SCE_GXM_CULL_CW);
}

static void set_front_depth_never(void) {
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_NEVER);
}

static void set_front_stencil_never(void) {
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_NEVER, SCE_GXM_STENCIL_OP_KEEP,
                              SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
}

static void set_front_stencil_equal(void) {
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP,
                              SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
}

static void set_front_stencil_equal_ref_1(void) {
    set_front_stencil_equal();
    sceGxmSetFrontStencilRef(render_context, 1);
}

static void set_two_sided(void) {
    sceGxmSetTwoSidedEnable(render_context, SCE_GXM_TWO_SIDED_ENABLED);
}

static void set_back_depth_never(void) {
    sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_NEVER);
}

static void set_two_sided_back_never(void) {
    set_two_sided();
    set_back_depth_never();
}

static void disable_front_fragment_program(void) {
    sceGxmSetFrontFragmentProgramEnable(render_context, SCE_GXM_FRAGMENT_PROGRAM_DISABLED);
}

static const struct reset_case cases[] = {
    { "control", NULL, NULL, NULL, 0 },
    { "viewport", set_quarter_viewport, NULL, NULL, 0 },
    { "viewport disabled", disable_viewport, NULL, NULL, 0 },
    { "viewport enabled again", set_quarter_viewport_then_disable, NULL, enable_viewport, 0 },
    { "region clip", set_region_clip, NULL, NULL, 0 },
    { "cull clockwise", set_cull_clockwise, NULL, NULL, 0 },
    { "front depth func never", set_front_depth_never, NULL, NULL, 0 },
    { "front stencil func never", set_front_stencil_never, NULL, NULL, 0 },
    { "front stencil equal", set_front_stencil_equal, NULL, NULL, 0 },
    { "front stencil ref", set_front_stencil_equal_ref_1, NULL, set_front_stencil_equal, 0 },
    { "two sided", set_two_sided_back_never, NULL, set_back_depth_never, 0 },
    { "back depth func", set_two_sided_back_never, NULL, set_two_sided, 0 },
    { "two sided back depth func always", set_two_sided, NULL, set_two_sided, 0 },
    { "front fragment program disabled", disable_front_fragment_program, NULL, NULL, 0 },
    { "region clip set between scenes", NULL, set_region_clip, NULL, 0 },
    { "viewport set between scenes", NULL, set_quarter_viewport, NULL, 0 },
    { "cull clockwise set between scenes", NULL, set_cull_clockwise, NULL, 0 },
    { "viewport depth", NULL, set_low_background_depth, set_front_depth_less, 0 },
    { "valid region", NULL, NULL, NULL, 1 },
};

#define CASE_COUNT (int)(sizeof(cases) / sizeof(cases[0]))

// Starts a scene with the state of render.h and the few states the header lists on top
static int begin_scene_1(void) {
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth_surface, 1.0f);
    const int begin = render_begin_surface(target, NULL, &color_surface, &depth_surface, SIZE, SIZE);
    if (begin < 0) {
        // Clears the error the render helpers keep, so the next scene starts clean
        render_end_surface();
        return begin;
    }
    sceGxmSetRegionClip(render_context, SCE_GXM_REGION_CLIP_NONE, 0, 0, 0, 0);
    sceGxmSetViewportEnable(render_context, SCE_GXM_VIEWPORT_ENABLED);
    sceGxmSetFrontFragmentProgramEnable(render_context, SCE_GXM_FRAGMENT_PROGRAM_ENABLED);
    sceGxmSetBackFragmentProgramEnable(render_context, SCE_GXM_FRAGMENT_PROGRAM_ENABLED);
    return 0;
}

// Runs scene 1 of a case and prints it. Returns whether it began.
static int run_scene_1(const struct reset_case *c) {
    fill_pattern();
    const int begin = begin_scene_1();
    PRINTF(begin, "%s: scene 1 begin", c->name);
    if (begin < 0)
        return 0;
    if (c->scene_1 != NULL)
        c->scene_1();
    draw_square(SIZE, GREEN);
    PRINTF(render_end_surface(), "%s: scene 1 render", c->name);
    report_pixels(c->name, 1, 0);
    return 1;
}

// Runs scene 2 of a case, which sets only what the case says, and prints it
static void run_scene_2(const struct reset_case *c) {
    fill_pattern();
    const SceGxmValidRegion *region = c->valid_region ? &valid_region : NULL;
    const int begin = sceGxmBeginScene(render_context, 0, target, region, NULL, NULL, &color_surface, &depth_surface);
    PRINTF(begin, "%s: scene 2 begin", c->name);
    if (begin < 0)
        return;
    // The helpers draw in pixels of the surface, which render_end_surface() set back to the frame
    render_set_transform(surface_matrix);
    if (c->scene_2 != NULL)
        c->scene_2();
    draw_square(c->valid_region ? VALID_SIZE : SIZE, GREEN);
    PRINTF(render_end_surface(), "%s: scene 2 render", c->name);
    report_pixels(c->name, 2, 0);
}

static void run_case(const struct reset_case *c) {
    if (!run_scene_1(c))
        return;
    if (c->between != NULL)
        c->between();
    run_scene_2(c);
}

// One scene that sets state, draws in green, flushes, then draws in red over the top quarter, and
// prints it
static void run_flush_case(const char *name, state_fn state) {
    fill_pattern();
    const int begin = begin_scene_1();
    PRINTF(begin, "%s: scene 1 begin", name);
    if (begin < 0)
        return;
    state();
    draw_square(SIZE, GREEN);
    const int flush = sceGxmMidSceneFlush(render_context, 0, NULL, NULL);
    render_rect(flat, 0.0f, 0.0f, SIZE, RED_ROWS, 0.5f, RED);
    PRINTF(render_end_surface(), "%s: scene 1 render", name);
    PRINTF(flush, "%s: mid scene flush", name);
    report_pixels(name, 1, 1);
}

// Makes the two blocks, the surfaces and the render target, and prints each step
static int setup(void) {
    const int render = render_init();
    PRINT("set up rendering", render);
    if (render < 0)
        return render;
    flat = render_color_program(NULL);
    const int program = flat == NULL ? -1 : 0;
    PRINT("create the color program", program);
    if (program < 0)
        return program;
    int error = 0;
    color_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the color memory", error);
    if (color_mem == NULL)
        return error;
    words = color_mem;
    error = 0;
    depth_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the depth memory", error);
    if (depth_mem == NULL)
        return error;
    sceClibMemset(depth_mem, 0, BLOCK_BYTES);
    const int color = sceGxmColorSurfaceInit(&color_surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                                             SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                             SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SIZE, SIZE, SIZE, color_mem);
    PRINT("set up the color surface", color);
    if (color < 0)
        return color;
    const int depth = sceGxmDepthStencilSurfaceInit(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                                    SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, SIZE, depth_mem, NULL);
    PRINT("set up the depth stencil surface", depth);
    if (depth < 0)
        return depth;
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth_surface, 1.0f);
    sceGxmDepthStencilSurfaceSetBackgroundStencil(&depth_surface, 0);
    const int created = render_create_target(SIZE, SIZE, &target);
    PRINT("create the render target", created);
    return created;
}

// Unmaps and frees the block at base, and returns the first error
static int free_memory(void *base) {
    const int unmapped = sceGxmUnmapMemory(base);
    if (unmapped < 0)
        return unmapped;
    const SceUID block = sceKernelFindMemBlockByAddr(base, 0);
    return block < 0 ? block : sceKernelFreeMemBlock(block);
}

int main(void) {
    if (setup() < 0)
        test_exit();
    for (int i = 0; i < CASE_COUNT; i++)
        run_case(&cases[i]);
    run_flush_case("viewport across a mid scene flush", set_quarter_viewport);
    run_flush_case("region clip across a mid scene flush", set_region_clip);
    PRINT("destroy the render target", sceGxmDestroyRenderTarget(target));
    PRINT("free the color memory", free_memory(color_mem));
    PRINT("free the depth memory", free_memory(depth_mem));
    test_exit();
    return 0;
}
