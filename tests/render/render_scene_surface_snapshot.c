// Checks whether sceGxmBeginScene takes a copy of the color surface and the depth stencil surface it
// is given, or whether the scene uses the structs as they are later, when the caller changes them
// after the scene began.
//
// The color surfaces are A8B8G8R8, linear, 64 by 64 pixels with a stride of 64, with the 32 bit output
// register size, drawn through a render target of 64 by 64. They live in one 64 KiB USER_RW_UNCACHE
// block: data A at the base of the block and data B 32 KiB in. Before each case every word of the
// block holds 0x5A5A5A5A. Each case starts from a surface S freshly made on data A with the full clip,
// and draws one red rectangle from (8, 8) to (24, 24), so 256 pixels, inside tile (0, 0). The color
// cases:
// - "no change": S as it is
// - "data B before begin": sceGxmColorSurfaceSetData(&S, B) before the scene begins
// - "data B after begin": the same call after the scene begins, before the draw
// - "data B after the draw": the same call after the draw, before the scene ends
// - "clip before begin": sceGxmColorSurfaceSetClip(&S, 0, 0, 15, 15) before the scene begins, which
//   keeps 64 pixels of the rectangle
// - "clip after begin": the same call after the scene begins, before the draw
// - "clip (0, 0, 4096, 4096) before begin": sceGxmColorSurfaceSetClip(&S, 0, 0, 4096, 4096) before
//   the scene begins. The clip reads back as (0, 0, 0, 0), which keeps none of the rectangle, while
//   the values as given keep all of it.
// - "copy of a B surface after begin": after the scene begins, the whole struct of a second surface,
//   made the same way on data B, is copied over S
// - "disabled after begin": sceGxmColorSurfaceInitDisabled(&S) after the scene begins
// - "format before begin": sceGxmColorSurfaceSetFormat(&S, U8U8U8U8_ARGB) before the scene begins,
//   which stores red as 0xFFFF0000, red and blue swapped in the A8B8G8R8 word
// - "format after begin": the same call after the scene begins, before the draw
//
// The depth stencil surface is DF32, linear, with a stride of 64, at the base of a second 64 KiB
// USER_RW_UNCACHE block, which holds 0x5A5A5A5A in every word before each case. Each depth case makes
// it again with force load disabled, then sets its force store mode and background depth, begins a
// scene on S with data A and this surface, and draws the same rectangle at depth 0.25 with the depth
// test ALWAYS and depth writes on. A force stored scene writes the 32 by 32 pixels of tile (0, 0),
// the 256 rectangle pixels at 0.25 and the other 768 at the background depth. The depth cases:
// - "depth control": force store on and a background depth of 1 before begin
// - "force store on after begin": force store off before begin, set on after begin
// - "force store off after begin": force store on before begin, set off after begin
// - "background 0.5 before begin": force store on and a background depth of 0.5 before begin
// - "background 0.5 after begin": force store on and a background depth of 1 before begin, set to 0.5
//   after begin
// - "force load on after begin": force store on and a background depth of 1 before begin, force load
//   set on after begin. Loaded elements would keep the fill instead of the background depth.
// - "depth data moved after begin": force store on and a background depth of 1 before begin, then
//   after begin sceGxmDepthStencilSurfaceInit makes the struct again on the depth block 32 KiB in,
//   with force store on and a background depth of 1. Stores to the moved data would show up as
//   changed words past the 4096 elements.
//
// The test first prints the result of each setup call, and stops after setup when one failed. Each
// case prints its begin scene result, the result of the surface call it makes when that call returns
// one, and the render result, all read after the scene ended. A color case then prints, for the 4096
// words of data A and then of data B, how many hold the red 0xFF0000FF, how many hold the swapped red
// 0xFFFF0000, how many still hold the fill and how many hold anything else, the indexes of the first
// and the last red word when there are any, the index and value of the first other word when there
// are any, and last the number of changed words of the block outside A and B. A depth case prints the
// red, fill and other counts of data A only, then for the first 4096 depth elements how many hold the
// fill, 0.25, 1, 0.5 and anything else, how many changed elements are outside tile (0, 0), the index
// and value of the first other element when there are any, and the number of changed words of the
// depth block past the 4096 elements.
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define KIB 0x400
#define WIDTH 64
#define HEIGHT 64
#define WORDS (WIDTH * HEIGHT)
#define BLOCK_BYTES (64 * KIB)
#define BLOCK_WORDS (BLOCK_BYTES / 4)
// Word index of data B in the color block
#define B_WORD (32 * KIB / 4)
#define TILE 32
#define FILL 0x5A5A5A5Au
#define RED 0xFF0000FFu
// Red with red and blue swapped in the word
#define SWAPPED_RED 0xFFFF0000u
#define RECT_X0 8.0f
#define RECT_Y0 8.0f
#define RECT_X1 24.0f
#define RECT_Y1 24.0f
#define RECT_DEPTH 0.25f
// The float bits of the depth values
#define DEPTH_QUARTER 0x3E800000u
#define DEPTH_ONE 0x3F800000u
#define DEPTH_HALF 0x3F000000u
// Byte offset of the moved depth data in the depth block
#define DEPTH_MOVED (32 * KIB)

// What a scan of one 4096 word color surface found
struct color_counts {
    int red, swapped, fill, other;
    int first_red, last_red;
    int first_other;
    unsigned int first_other_value;
};

static unsigned char *color_mem, *depth_mem;
static volatile unsigned int *color_words, *depth_words;
static SceGxmColorSurface surface;
static SceGxmColorSurface surface_b;
static SceGxmDepthStencilSurface depth_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;

// Stores the fill into every word of a block, one volatile store each
static void fill_block(volatile unsigned int *words) {
    for (int i = 0; i < BLOCK_WORDS; i++)
        words[i] = FILL;
}

// Makes a color surface on the color block, first_word words in
static int init_color(SceGxmColorSurface *color, int first_word) {
    return sceGxmColorSurfaceInit(color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                  SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH, HEIGHT,
                                  WIDTH, color_mem + first_word * 4);
}

// Counts the words of the color surface first_word words into the block
static void scan_color(struct color_counts *c, int first_word) {
    sceClibMemset(c, 0, sizeof(*c));
    c->first_red = -1;
    c->first_other = -1;
    for (int i = 0; i < WORDS; i++) {
        const unsigned int word = color_words[first_word + i];
        if (word == RED) {
            if (c->first_red < 0)
                c->first_red = i;
            c->last_red = i;
            c->red++;
        } else if (word == SWAPPED_RED) {
            c->swapped++;
        } else if (word == FILL) {
            c->fill++;
        } else {
            if (c->first_other < 0) {
                c->first_other = i;
                c->first_other_value = word;
            }
            c->other++;
        }
    }
}

static void print_color(const char *name, const char *what, const struct color_counts *c) {
    PRINTF(c->red, "%s: %s red words", name, what);
    PRINTF(c->swapped, "%s: %s swapped red words", name, what);
    PRINTF(c->fill, "%s: %s fill words", name, what);
    PRINTF(c->other, "%s: %s other words", name, what);
    if (c->red > 0) {
        PRINTF(c->first_red, "%s: %s first red index", name, what);
        PRINTF(c->last_red, "%s: %s last red index", name, what);
    }
    if (c->other > 0) {
        PRINTF(c->first_other, "%s: %s first other index", name, what);
        PRINTF(c->first_other_value, "%s: %s first other value", name, what);
    }
}

// Returns how many words of the color block outside data A and data B no longer hold the fill
static int color_outside_changed(void) {
    int changed = 0;
    for (int i = 0; i < BLOCK_WORDS; i++) {
        const int in_a = i < WORDS;
        const int in_b = i >= B_WORD && i < B_WORD + WORDS;
        if (!in_a && !in_b && color_words[i] != FILL)
            changed++;
    }
    return changed;
}

// Starts a scene on S with depth, a depth stencil surface or NULL
static int begin_scene(const SceGxmDepthStencilSurface *depth) {
    return render_begin_surface(target, NULL, &surface, depth, WIDTH, HEIGHT);
}

static void draw_rect(void) {
    render_rect(program, RECT_X0, RECT_Y0, RECT_X1, RECT_Y1, RECT_DEPTH, RED);
}

enum color_kind {
    COLOR_NO_CHANGE,
    COLOR_DATA_BEFORE,
    COLOR_DATA_AFTER_BEGIN,
    COLOR_DATA_AFTER_DRAW,
    COLOR_CLIP_BEFORE,
    COLOR_CLIP_AFTER_BEGIN,
    COLOR_CLIP_WRAP_BEFORE,
    COLOR_COPY_AFTER_BEGIN,
    COLOR_DISABLED_AFTER_BEGIN,
    COLOR_FORMAT_BEFORE,
    COLOR_FORMAT_AFTER_BEGIN,
};

static const struct {
    const char *name;
    enum color_kind kind;
} color_cases[] = {
    { "no change", COLOR_NO_CHANGE },
    { "data B before begin", COLOR_DATA_BEFORE },
    { "data B after begin", COLOR_DATA_AFTER_BEGIN },
    { "data B after the draw", COLOR_DATA_AFTER_DRAW },
    { "clip before begin", COLOR_CLIP_BEFORE },
    { "clip after begin", COLOR_CLIP_AFTER_BEGIN },
    { "clip (0, 0, 4096, 4096) before begin", COLOR_CLIP_WRAP_BEFORE },
    { "copy of a B surface after begin", COLOR_COPY_AFTER_BEGIN },
    { "disabled after begin", COLOR_DISABLED_AFTER_BEGIN },
    { "format before begin", COLOR_FORMAT_BEFORE },
    { "format after begin", COLOR_FORMAT_AFTER_BEGIN },
};

// Makes the surface change of a color case at its point, before begin, after begin or after the
// draw. Returns the result of the call, or 0 for a call with no result.
static int color_change(enum color_kind kind) {
    switch (kind) {
    case COLOR_DATA_BEFORE:
    case COLOR_DATA_AFTER_BEGIN:
    case COLOR_DATA_AFTER_DRAW:
        return sceGxmColorSurfaceSetData(&surface, color_mem + B_WORD * 4);
    case COLOR_CLIP_BEFORE:
    case COLOR_CLIP_AFTER_BEGIN:
        sceGxmColorSurfaceSetClip(&surface, 0, 0, 15, 15);
        return 0;
    case COLOR_CLIP_WRAP_BEFORE:
        sceGxmColorSurfaceSetClip(&surface, 0, 0, 4096, 4096);
        return 0;
    case COLOR_COPY_AFTER_BEGIN:
        sceClibMemcpy(&surface, &surface_b, sizeof(surface));
        return 0;
    case COLOR_DISABLED_AFTER_BEGIN:
        return sceGxmColorSurfaceInitDisabled(&surface);
    case COLOR_FORMAT_BEFORE:
    case COLOR_FORMAT_AFTER_BEGIN:
        return sceGxmColorSurfaceSetFormat(&surface, SCE_GXM_COLOR_FORMAT_U8U8U8U8_ARGB);
    case COLOR_NO_CHANGE:
        break;
    }
    return 0;
}

// Whether the change of a color case is a call that returns a result
static int has_result(enum color_kind kind) {
    return kind == COLOR_DATA_BEFORE || kind == COLOR_DATA_AFTER_BEGIN || kind == COLOR_DATA_AFTER_DRAW ||
           kind == COLOR_DISABLED_AFTER_BEGIN || kind == COLOR_FORMAT_BEFORE || kind == COLOR_FORMAT_AFTER_BEGIN;
}

static void run_color_case(const char *name, enum color_kind kind) {
    const int init = init_color(&surface, 0);
    if (init < 0) {
        PRINTF(init, "%s: color surface init", name);
        return;
    }
    fill_block(color_words);
    const int before = kind == COLOR_DATA_BEFORE || kind == COLOR_CLIP_BEFORE || kind == COLOR_CLIP_WRAP_BEFORE ||
                       kind == COLOR_FORMAT_BEFORE;
    const int after_draw = kind == COLOR_DATA_AFTER_DRAW;
    int change = 0;
    if (before)
        change = color_change(kind);
    const int begin = begin_scene(NULL);
    if (begin >= 0) {
        if (!before && !after_draw)
            change = color_change(kind);
        draw_rect();
        if (after_draw)
            change = color_change(kind);
    }
    const int result = render_end_surface();
    struct color_counts a, b;
    scan_color(&a, 0);
    scan_color(&b, B_WORD);
    const int outside = color_outside_changed();
    PRINTF(begin, "%s: begin scene", name);
    if (has_result(kind) && (before || begin >= 0))
        PRINTF(change, "%s: surface call", name);
    PRINTF(result, "%s: render", name);
    print_color(name, "data A", &a);
    print_color(name, "data B", &b);
    PRINTF(outside, "%s: changed words outside A and B", name);
}

enum depth_kind {
    DEPTH_CONTROL,
    DEPTH_STORE_ON_AFTER_BEGIN,
    DEPTH_STORE_OFF_AFTER_BEGIN,
    DEPTH_BACKGROUND_BEFORE,
    DEPTH_BACKGROUND_AFTER_BEGIN,
    DEPTH_LOAD_ON_AFTER_BEGIN,
    DEPTH_MOVED_AFTER_BEGIN,
};

static const struct {
    const char *name;
    enum depth_kind kind;
} depth_cases[] = {
    { "depth control", DEPTH_CONTROL },
    { "force store on after begin", DEPTH_STORE_ON_AFTER_BEGIN },
    { "force store off after begin", DEPTH_STORE_OFF_AFTER_BEGIN },
    { "background 0.5 before begin", DEPTH_BACKGROUND_BEFORE },
    { "background 0.5 after begin", DEPTH_BACKGROUND_AFTER_BEGIN },
    { "force load on after begin", DEPTH_LOAD_ON_AFTER_BEGIN },
    { "depth data moved after begin", DEPTH_MOVED_AFTER_BEGIN },
};

// Makes the depth stencil surface on data with force load off, then the force store mode and the
// background depth a depth case has before begin
static int init_depth_at(enum depth_kind kind, unsigned char *data) {
    const int init = sceGxmDepthStencilSurfaceInit(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32,
                                                   SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, WIDTH, data, NULL);
    if (init < 0)
        return init;
    const int store = kind != DEPTH_STORE_ON_AFTER_BEGIN;
    sceGxmDepthStencilSurfaceSetForceLoadMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&depth_surface, store ? SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED
                                                                     : SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth_surface, kind == DEPTH_BACKGROUND_BEFORE ? 0.5f : 1.0f);
    return 0;
}

static int init_depth(enum depth_kind kind) {
    return init_depth_at(kind, depth_mem);
}

// Makes the depth surface change of a depth case after the scene began. Returns the result of the
// call, or 0 for a call with no result.
static int depth_change(enum depth_kind kind) {
    switch (kind) {
    case DEPTH_STORE_ON_AFTER_BEGIN:
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
        break;
    case DEPTH_STORE_OFF_AFTER_BEGIN:
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
        break;
    case DEPTH_BACKGROUND_AFTER_BEGIN:
        sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth_surface, 0.5f);
        break;
    case DEPTH_LOAD_ON_AFTER_BEGIN:
        sceGxmDepthStencilSurfaceSetForceLoadMode(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
        break;
    case DEPTH_MOVED_AFTER_BEGIN:
        return init_depth_at(kind, depth_mem + DEPTH_MOVED);
    case DEPTH_CONTROL:
    case DEPTH_BACKGROUND_BEFORE:
        break;
    }
    return 0;
}

// Depth writes on with the depth test ALWAYS
static void depth_writes_on(void) {
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetBackDepthWriteEnable(render_context, SCE_GXM_DEPTH_WRITE_ENABLED);
}

// What a scan of the depth block found
struct depth_counts {
    int fill, quarter, one, half, other;
    int outside_tile;
    int first_other;
    unsigned int first_other_value;
    int past;
};

static void scan_depth(struct depth_counts *d) {
    sceClibMemset(d, 0, sizeof(*d));
    d->first_other = -1;
    for (int i = 0; i < BLOCK_WORDS; i++) {
        const unsigned int word = depth_words[i];
        if (i >= WORDS) {
            d->past += word != FILL;
            continue;
        }
        if (word != FILL && (i % WIDTH >= TILE || i / WIDTH >= TILE))
            d->outside_tile++;
        if (word == FILL) {
            d->fill++;
        } else if (word == DEPTH_QUARTER) {
            d->quarter++;
        } else if (word == DEPTH_ONE) {
            d->one++;
        } else if (word == DEPTH_HALF) {
            d->half++;
        } else {
            if (d->first_other < 0) {
                d->first_other = i;
                d->first_other_value = word;
            }
            d->other++;
        }
    }
}

static void print_depth(const char *name, const struct depth_counts *d) {
    PRINTF(d->fill, "%s: depth fill elements", name);
    PRINTF(d->quarter, "%s: depth elements of 0.25", name);
    PRINTF(d->one, "%s: depth elements of 1", name);
    PRINTF(d->half, "%s: depth elements of 0.5", name);
    PRINTF(d->other, "%s: depth other elements", name);
    PRINTF(d->outside_tile, "%s: changed depth elements outside tile (0, 0)", name);
    if (d->other > 0) {
        PRINTF(d->first_other, "%s: depth first other index", name);
        PRINTF(d->first_other_value, "%s: depth first other value", name);
    }
    PRINTF(d->past, "%s: changed depth words past the surface", name);
}

static void run_depth_case(const char *name, enum depth_kind kind) {
    const int color_init = init_color(&surface, 0);
    const int depth_init = init_depth(kind);
    if (color_init < 0 || depth_init < 0) {
        PRINTF(color_init, "%s: color surface init", name);
        PRINTF(depth_init, "%s: depth stencil surface init", name);
        return;
    }
    fill_block(color_words);
    fill_block(depth_words);
    const int begin = begin_scene(&depth_surface);
    int change = 0;
    if (begin >= 0) {
        change = depth_change(kind);
        depth_writes_on();
        draw_rect();
    }
    const int result = render_end_surface();
    struct color_counts a;
    struct depth_counts d;
    scan_color(&a, 0);
    scan_depth(&d);
    PRINTF(begin, "%s: begin scene", name);
    if (kind == DEPTH_MOVED_AFTER_BEGIN && begin >= 0)
        PRINTF(change, "%s: surface call", name);
    PRINTF(result, "%s: render", name);
    PRINTF(a.red, "%s: data A red words", name);
    PRINTF(a.fill, "%s: data A fill words", name);
    PRINTF(a.other, "%s: data A other words", name);
    print_depth(name, &d);
}

// Makes the blocks, the B surface and the render target, and prints each step
static int setup(void) {
    const int render = render_init();
    PRINT("set up rendering", render);
    if (render < 0)
        return render;
    program = render_color_program(NULL);
    const int made = program == NULL ? -1 : 0;
    PRINT("make the color program", made);
    if (made < 0)
        return made;
    int error = 0;
    color_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the color memory", error);
    if (color_mem == NULL)
        return error;
    error = 0;
    depth_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the depth memory", error);
    if (depth_mem == NULL)
        return error;
    color_words = (volatile unsigned int *)color_mem;
    depth_words = (volatile unsigned int *)depth_mem;
    const int init_a = init_color(&surface, 0);
    PRINT("color surface init on data A", init_a);
    const int init_b = init_color(&surface_b, B_WORD);
    PRINT("color surface init on data B", init_b);
    const int depth_init = init_depth(DEPTH_CONTROL);
    PRINT("depth stencil surface init", depth_init);
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    if (init_a < 0)
        return init_a;
    if (init_b < 0)
        return init_b;
    if (depth_init < 0)
        return depth_init;
    return created;
}

int main(void) {
    if (setup() < 0)
        test_exit();
    for (unsigned int i = 0; i < sizeof(color_cases) / sizeof(color_cases[0]); i++)
        run_color_case(color_cases[i].name, color_cases[i].kind);
    for (unsigned int i = 0; i < sizeof(depth_cases) / sizeof(depth_cases[0]); i++)
        run_depth_case(depth_cases[i].name, depth_cases[i].kind);
    sceGxmDestroyRenderTarget(target);
    test_exit();
    return 0;
}
