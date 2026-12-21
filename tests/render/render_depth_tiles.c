// Checks which parts of depth and stencil memory a force store writes after a scene, and where the
// depth and stencil of one pixel go in memory, for each depth stencil format in the tiled and the
// linear layout.
//
// The depth stencil surfaces are 128 by 64 samples with a stride of 128 samples, in the formats
// S8D24, D16, DF32, DF32M, S8, DF32_S8 and DF32M_S8, each tiled and linear. Each has force load
// disabled, force store enabled, a background depth of 1 and a background stencil of 0. Their depth
// data is at the base of one 64 KiB USER_RW_UNCACHE block, except for S8, which has no depth data.
// S8, DF32_S8 and DF32M_S8 have their stencil data at the base of a second 64 KiB USER_RW_UNCACHE
// block. The other formats have no stencil data, and the stencil block is not reported for them. The
// color surface is a linear A8B8G8R8 surface of 128 by 64 pixels with a stride of 128, at the base of
// a third block, with a render target of 128 by 64.
//
// Each case fills the depth block and the stencil block with 0x5A bytes, then runs one scene with no
// clear. A draw that writes depth uses the depth test ALWAYS with depth writes on, and a stencil test
// that always passes and replaces the stencil with 0x42. The cases, each on every surface:
// - "rect": a rectangle from (4, 4) to (12, 12) at depth 0.25 that writes depth and stencil, inside
//   tile (0, 0)
// - "no draws": a scene with no draws
// - "rect without writes": the same rectangle with depth writes off and the stencil op KEEP
// - "probe (37, 5)": a rectangle from (37, 5) to (38, 6) at depth 0.25 that writes depth and
//   stencil, which covers the one pixel (37, 5)
// - "probe (5, 37)": the same for the one pixel (5, 37)
//
// The test first prints the result of each setup call, and the init result of each depth stencil
// surface. A surface whose init failed has no cases. Each case prints its begin scene and render
// results, then reports the depth block and the stencil block the surface uses, all read after the
// scene ended. A case whose scene doesn't begin draws nothing and prints no reports.
//
// A report counts elements of the block, which are 4 bytes for S8D24 and the DF32 formats, 2 bytes
// for D16 and 1 byte for stencil. An element is changed when it no longer holds 0x5A in every byte.
// The first 128 times 64 elements are split into 8 tiles. For the tiled layout tile n is elements
// n times 1024 to n times 1024 plus 1023. For the linear layout element i is the sample (i % 128,
// i / 128), and a tile is the 32 by 32 samples of the surface from (32 x, 32 y).
// A report prints:
// - the number of changed elements in the block
// - for the cases other than the probes, the first 4 distinct changed values in order of first
//   appearance, with how many elements hold each
// - when any element changed, the changed elements of each tile that has any, or one line with the
//   count of each tile when all 8 tiles have the same nonzero count, and the changed elements past
//   the 8 tiles when there are any
// - for the probes, when any element changed, the probe value, which is the changed value of the
//   first 4 distinct ones that the fewest elements hold, the first of them on a tie, with how many
//   elements hold it and the indexes of the first 4 of them
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define WIDTH 128
#define HEIGHT 64
#define SURFACE_ELEMENTS (WIDTH * HEIGHT)
#define BLOCK_BYTES (64 * 1024)
#define TILE 32
#define TILE_ELEMENTS (TILE * TILE)
#define TILES (SURFACE_ELEMENTS / TILE_ELEMENTS)
#define TILES_X (WIDTH / TILE)
#define FILL_WORD 0x5A5A5A5Au
#define GREEN 0xFF00FF00u
#define STENCIL_REF 0x42
#define MAX_VALUES 4
#define MAX_INDEXES 4

struct format_info {
    const char *name;
    SceGxmDepthStencilFormat format;
    // Bytes of a depth element, 0 when the format has no depth data
    unsigned int depth_bytes;
    // Whether the format has separate stencil data
    int stencil;
};

static const struct format_info formats[] = {
    { "S8D24", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, 4, 0 },
    { "D16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16, 2, 0 },
    { "DF32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, 4, 0 },
    { "DF32M", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M, 4, 0 },
    { "S8", SCE_GXM_DEPTH_STENCIL_FORMAT_S8, 0, 1 },
    { "DF32_S8", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8, 4, 1 },
    { "DF32M_S8", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M_S8, 4, 1 },
};

#define FORMAT_COUNT (int)(sizeof(formats) / sizeof(formats[0]))

static const struct {
    const char *name;
    SceGxmDepthStencilSurfaceType type;
} layouts[] = {
    { "tiled", SCE_GXM_DEPTH_STENCIL_SURFACE_TILED },
    { "linear", SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR },
};

#define LAYOUT_COUNT (int)(sizeof(layouts) / sizeof(layouts[0]))

enum case_kind { CASE_RECT, CASE_NO_DRAWS, CASE_NO_WRITES, CASE_PROBE };

static const struct depth_case {
    const char *name;
    enum case_kind kind;
    float x0, y0, x1, y1;
} cases[] = {
    { "rect", CASE_RECT, 4, 4, 12, 12 },
    { "no draws", CASE_NO_DRAWS, 0, 0, 0, 0 },
    { "rect without writes", CASE_NO_WRITES, 4, 4, 12, 12 },
    { "probe (37, 5)", CASE_PROBE, 37, 5, 38, 6 },
    { "probe (5, 37)", CASE_PROBE, 5, 37, 6, 38 },
};

// What a scan of one block found
struct report {
    int changed;
    unsigned int values[MAX_VALUES];
    int counts[MAX_VALUES];
    int distinct;
    int tiles[TILES];
    int past;
    unsigned int probe_value;
    int probe_count;
    unsigned int indexes[MAX_INDEXES];
    int index_count;
};

static unsigned char *color_mem, *depth_mem, *stencil_mem;
static SceGxmColorSurface color_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static SceGxmDepthStencilSurface surfaces[FORMAT_COUNT][LAYOUT_COUNT];
// Whether the depth stencil surface of a format and layout was made
static int ready[FORMAT_COUNT][LAYOUT_COUNT];
static struct report depth_report, stencil_report;

// Stores 0x5A5A5A5A into every word of a block, one volatile store each
static void fill_block(unsigned char *mem) {
    volatile unsigned int *words = (volatile unsigned int *)mem;
    for (int i = 0; i < BLOCK_BYTES / 4; i++)
        words[i] = FILL_WORD;
}

// Reads element i of a block of size byte elements
static unsigned int read_element(const unsigned char *mem, unsigned int size, unsigned int i) {
    if (size == 4)
        return ((const volatile unsigned int *)mem)[i];
    if (size == 2)
        return ((const volatile unsigned short *)mem)[i];
    return ((const volatile unsigned char *)mem)[i];
}

// The tile of element i, which is below SURFACE_ELEMENTS
static unsigned int tile_of(unsigned int i, int linear) {
    if (!linear)
        return i / TILE_ELEMENTS;
    const unsigned int x = i % WIDTH;
    const unsigned int y = i / WIDTH;
    return (y / TILE) * TILES_X + x / TILE;
}

// Remembers a changed value, or adds one to its count. Values after the first 4 are not kept.
static void note_value(struct report *r, unsigned int value) {
    for (int i = 0; i < r->distinct; i++) {
        if (r->values[i] == value) {
            r->counts[i]++;
            return;
        }
    }
    if (r->distinct < MAX_VALUES) {
        r->values[r->distinct] = value;
        r->counts[r->distinct] = 1;
        r->distinct++;
    }
}

// Reads every element of a block into r. For a probe it reads the block again for the indexes of the
// probe value.
static void scan(struct report *r, const unsigned char *mem, unsigned int size, int linear, int probe) {
    sceClibMemset(r, 0, sizeof(*r));
    const unsigned int count = BLOCK_BYTES / size;
    const unsigned int fill = size == 4 ? FILL_WORD : size == 2 ? (FILL_WORD & 0xFFFF) : (FILL_WORD & 0xFF);
    for (unsigned int i = 0; i < count; i++) {
        const unsigned int value = read_element(mem, size, i);
        if (value == fill)
            continue;
        r->changed++;
        note_value(r, value);
        if (i >= SURFACE_ELEMENTS)
            r->past++;
        else
            r->tiles[tile_of(i, linear)]++;
    }
    if (!probe || r->distinct == 0)
        return;
    int fewest = 0;
    for (int v = 1; v < r->distinct; v++) {
        if (r->counts[v] < r->counts[fewest])
            fewest = v;
    }
    r->probe_value = r->values[fewest];
    r->probe_count = r->counts[fewest];
    for (unsigned int i = 0; i < count && r->index_count < MAX_INDEXES; i++) {
        if (read_element(mem, size, i) == r->probe_value)
            r->indexes[r->index_count++] = i;
    }
}

static void print_report(const char *name, const char *what, const struct report *r, int linear, int probe) {
    PRINTF(r->changed, "%s: %s changed elements", name, what);
    if (!probe) {
        for (int v = 0; v < r->distinct; v++) {
            PRINTF(r->values[v], "%s: %s value %d", name, what, v + 1);
            PRINTF(r->counts[v], "%s: %s elements with value %d", name, what, v + 1);
        }
    }
    if (r->changed > 0) {
        int same = 1;
        for (int t = 1; t < TILES; t++) {
            if (r->tiles[t] != r->tiles[0])
                same = 0;
        }
        if (same && r->tiles[0] > 0) {
            PRINTF(r->tiles[0], "%s: %s changed elements in each tile", name, what);
        } else {
            for (int t = 0; t < TILES; t++) {
                if (r->tiles[t] == 0)
                    continue;
                if (linear)
                    PRINTF(r->tiles[t], "%s: %s changed elements in tile (%d, %d)", name, what, t % TILES_X,
                           t / TILES_X);
                else
                    PRINTF(r->tiles[t], "%s: %s changed elements in elements %d to %d", name, what,
                           t * TILE_ELEMENTS, t * TILE_ELEMENTS + TILE_ELEMENTS - 1);
            }
        }
        if (r->past > 0)
            PRINTF(r->past, "%s: %s changed elements past the tiles", name, what);
    }
    if (probe && r->distinct > 0) {
        PRINTF(r->probe_value, "%s: %s probe value", name, what);
        PRINTF(r->probe_count, "%s: %s elements with the probe value", name, what);
        for (int i = 0; i < r->index_count; i++)
            PRINTF(r->indexes[i], "%s: %s probe value index %d", name, what, i + 1);
    }
}

// Sets the depth writes and the stencil op on pass of a stencil test that always passes, with the
// depth test ALWAYS and the stencil ref 0x42
static void depth_state(SceGxmDepthWriteMode write, SceGxmStencilOp pass) {
    sceGxmSetFrontDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetBackDepthFunc(render_context, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(render_context, write);
    sceGxmSetBackDepthWriteEnable(render_context, write);
    sceGxmSetFrontStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                              SCE_GXM_STENCIL_OP_KEEP, pass, 0xFF, 0xFF);
    sceGxmSetBackStencilFunc(render_context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                             SCE_GXM_STENCIL_OP_KEEP, pass, 0xFF, 0xFF);
    sceGxmSetFrontStencilRef(render_context, STENCIL_REF);
    sceGxmSetBackStencilRef(render_context, STENCIL_REF);
}

static void draw_case(const struct depth_case *c) {
    switch (c->kind) {
    case CASE_RECT:
    case CASE_PROBE:
        depth_state(SCE_GXM_DEPTH_WRITE_ENABLED, SCE_GXM_STENCIL_OP_REPLACE);
        render_rect(program, c->x0, c->y0, c->x1, c->y1, 0.25f, GREEN);
        break;
    case CASE_NO_WRITES:
        depth_state(SCE_GXM_DEPTH_WRITE_DISABLED, SCE_GXM_STENCIL_OP_KEEP);
        render_rect(program, c->x0, c->y0, c->x1, c->y1, 0.25f, GREEN);
        break;
    case CASE_NO_DRAWS:
        break;
    }
}

static void run_case(int f, int l, const struct depth_case *c) {
    const struct format_info *format = &formats[f];
    const int linear = layouts[l].type == SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR;
    const int probe = c->kind == CASE_PROBE;
    char name[64];
    sceClibSnprintf(name, sizeof(name), "%s %s, %s", format->name, layouts[l].name, c->name);
    fill_block(depth_mem);
    fill_block(stencil_mem);
    const int begin = render_begin_surface(target, NULL, &color_surface, &surfaces[f][l], WIDTH, HEIGHT);
    if (begin >= 0)
        draw_case(c);
    const int result = render_end_surface();
    if (begin >= 0) {
        if (format->depth_bytes > 0)
            scan(&depth_report, depth_mem, format->depth_bytes, linear, probe);
        if (format->stencil)
            scan(&stencil_report, stencil_mem, 1, linear, probe);
    }
    PRINTF(begin, "%s: begin scene", name);
    PRINTF(result, "%s: render", name);
    if (begin < 0)
        return;
    if (format->depth_bytes > 0)
        print_report(name, "depth", &depth_report, linear, probe);
    if (format->stencil)
        print_report(name, "stencil", &stencil_report, linear, probe);
}

// Makes the memory blocks, the color surface and the render target, and prints each step
static void setup_surfaces(void) {
    int error = 0;
    color_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the color memory", error);
    error = 0;
    depth_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the depth memory", error);
    error = 0;
    stencil_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the stencil memory", error);
    if (color_mem == NULL || depth_mem == NULL || stencil_mem == NULL)
        test_exit();
    const int init = sceGxmColorSurfaceInit(&color_surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                            SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, WIDTH,
                                            HEIGHT, WIDTH, color_mem);
    PRINT("set up the color surface", init);
    const int created = render_create_target(WIDTH, HEIGHT, &target);
    PRINT("create the render target", created);
    if (init < 0 || created < 0)
        test_exit();
}

// Makes the depth stencil surface of each format and layout, and prints each init result
static void setup_depth_surfaces(void) {
    for (int f = 0; f < FORMAT_COUNT; f++) {
        for (int l = 0; l < LAYOUT_COUNT; l++) {
            SceGxmDepthStencilSurface *surface = &surfaces[f][l];
            void *depth = formats[f].depth_bytes > 0 ? depth_mem : NULL;
            void *stencil = formats[f].stencil ? stencil_mem : NULL;
            const int init =
                sceGxmDepthStencilSurfaceInit(surface, formats[f].format, layouts[l].type, WIDTH, depth, stencil);
            PRINTF(init, "%s %s: depth stencil surface init", formats[f].name, layouts[l].name);
            if (init < 0)
                continue;
            sceGxmDepthStencilSurfaceSetBackgroundDepth(surface, 1.0f);
            sceGxmDepthStencilSurfaceSetBackgroundStencil(surface, 0);
            sceGxmDepthStencilSurfaceSetForceLoadMode(surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
            sceGxmDepthStencilSurfaceSetForceStoreMode(surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
            ready[f][l] = 1;
        }
    }
}

int main(void) {
    const int setup = render_init();
    PRINT("set up rendering", setup);
    if (setup < 0)
        test_exit();
    program = render_color_program(NULL);
    PRINT("create the color program", program == NULL ? -1 : 0);
    if (program == NULL)
        test_exit();
    setup_surfaces();
    setup_depth_surfaces();
    for (int f = 0; f < FORMAT_COUNT; f++) {
        for (int l = 0; l < LAYOUT_COUNT; l++) {
            if (!ready[f][l])
                continue;
            for (int c = 0; c < (int)(sizeof(cases) / sizeof(cases[0])); c++)
                run_case(f, l, &cases[c]);
        }
    }
    test_exit();
    return 0;
}
