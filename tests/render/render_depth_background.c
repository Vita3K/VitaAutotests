// Checks what the background depth, stencil and mask of a depth stencil surface do: the values a
// scene starts from when force load is off, what a force store writes for them, whether force load
// takes memory over them, and what the getters return after each set. It also checks which stencil
// functions a draw may use on a format with no stencil.
//
// The depth stencil surfaces are tiled, 64 by 64 samples with a stride of 64, in the formats S8D24,
// D16, DF32 and DF32M, with their depth data at the base of one 64 KiB USER_RW_UNCACHE block and no
// stencil data. S8D24 keeps the stencil in the top byte of each word. DF32M stores the mask in bit 31
// of each word, set for true and clear for false, and force load reads it back from memory.
// Every surface has force store enabled. The color surface is a linear A8B8G8R8 surface of 64 by 64
// pixels with a stride of 64, at the base of a second block, with a render target of 64 by 64.
//
// Right after init, with the default background values and force load off, each format runs two
// scenes of one draw each, a rectangle at depth 0.5 with the depth test ALWAYS, no writes, and the
// stencil test NEVER in the first and EQUAL with ref 0 in the second.
//
// Each case sets the background depth, stencil and mask and the force load mode, then prints the
// three getters. It writes 0 to the color surface and fills the depth block. With force load off the
// fill is 0x5A in every byte. With force load on it is depth 0.25, plus stencil 0x11 for S8D24, which
// is 0x11400000 for S8D24, 0x4000 for D16, 0x3E800000 for DF32 and 0xBE800000 for DF32M, the DF32
// value with bit 31 set. Then one scene with no clear draws eight green probe rectangles of 4 by 4
// pixels, all in tile (0, 0), in this order:
// - probes 1 to 3: the depth test LESS at depth 0.6, 0.4 and 0.2, from (4, 4), (12, 4) and (20, 4),
//   with the stencil test ALWAYS
// - probes 4 to 6: the stencil test EQUAL with ref 0x33, 0x11 and 0x00 and a compare mask of 0xFF,
//   from (4, 12), (12, 12) and (20, 12), at depth 0.5 with the depth test ALWAYS. They are drawn on
//   S8D24 only. D16, DF32 and DF32M have no stencil, and the EQUAL stencil scene shows what such a
//   draw does on them
// - probe 7: the depth and stencil tests ALWAYS at depth 0.5, from (28, 4)
// - probe 8: the depth and stencil tests ALWAYS at depth 0.125 with depth writes on, from (4, 20).
//   On S8D24 it also replaces the stencil with ref 0x55 where it draws
// Probes 1 to 7 write no depth and keep the stencil.
// The cases, in order, with the background depth, stencil and mask they set:
// - "depth 0.5": 0.5, 0x00, true, force load off
// - "stencil 0x33": 1, 0x33, true, force load off
// - "mask false": 1, 0x00, false, force load off
// - "mask true": 1, 0x00, true, force load off, right after the mask false case
// - "depth 0.5 and stencil 0x33": 0.5, 0x33, true, force load off
// - "depth 0.75": 0.75, 0x00, true, force load off, on S8D24 and D16 only
// - "depth 1/3": 1/3, 0x00, true, force load off, on S8D24 and D16 only
// - "force load": 0.5, 0x33, true, force load on
// - "force load, mask false": 0.5, 0x33, false, force load on
// - "force load, bit 31 clear": 0.5, 0x33, true, force load on, on DF32M only, with the fill
//   0x3E800000, which has bit 31 clear
//
// The test first prints the result of each setup call, then for each format the init result, the
// three getters right after init on one line, and the result of each of the two stencil scenes, which
// is the first error of its begin, its draw and sceGxmEndScene. A format whose init failed has no
// cases. Each case prints:
// - one line with the background depth from the getter as float bits, the background stencil, and
//   the background mask as 1 or 0, read right after the sets
// - its begin scene result, and its render result, the first error of its draws and of sceGxmEndScene
// Then, all read after the scene ended:
// - the number of depth elements of the block that differ from the fill, 4 bytes each, 2 for D16
// - when any differ, the differing elements of each tile that has any, where tile n is elements n
//   times 1024 to n times 1024 plus 1023, and those past the 4 tiles when there are any
// - the element of sample (28, 28), which no probe covers, in tile (0, 0), and how many elements of
//   tile (0, 0) hold the same value
// - the element of sample (4, 20), under probe 8
// - one line with the green pixels of each probe, 1 to 8 in order, 16 when the probe drew all its
//   pixels, and -1 for a probe the format doesn't draw
// A case whose scene doesn't begin prints no reports.
#include <stdbool.h>

#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/sysmem.h>

#include "render.h"
#include "test.h"

#define SIZE 64
#define PIXELS (SIZE * SIZE)
#define BLOCK_BYTES (64 * 1024)
#define TILE 32
#define TILE_ELEMENTS (TILE * TILE)
#define TILES (PIXELS / TILE_ELEMENTS)
#define FILL_WORD 0x5A5A5A5Au
#define GREEN 0xFF00FF00u
#define PROBE_SIZE 4
#define PROBE_COUNT 8
// The probe with depth writes on
#define WRITE_PROBE 7
// Sample (28, 28) of tile (0, 0), which no probe covers
#define UNTOUCHED_X 28
#define UNTOUCHED_Y 28
#define MASK_BIT 0x80000000u

// The background mask getter and setter, which the vitasdk headers don't declare
bool sceGxmDepthStencilSurfaceGetBackgroundMask(const SceGxmDepthStencilSurface *surface);
void sceGxmDepthStencilSurfaceSetBackgroundMask(SceGxmDepthStencilSurface *surface, bool backgroundMask);

// What a format holds, for the cases and probes it runs
#define HAS_STENCIL 1
#define INTEGER_DEPTH 2
#define HAS_MASK_BIT 4

struct format_info {
    const char *name;
    SceGxmDepthStencilFormat format;
    // Bytes of a depth element
    unsigned int bytes;
    // The word the block holds for depth 0.25 and stencil 0x11 in this format
    unsigned int load_word;
    unsigned int flags;
};

static const struct format_info formats[] = {
    { "S8D24", SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, 4, 0x11400000u, HAS_STENCIL | INTEGER_DEPTH },
    { "D16", SCE_GXM_DEPTH_STENCIL_FORMAT_D16, 2, 0x40004000u, INTEGER_DEPTH },
    { "DF32", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, 4, 0x3E800000u, 0 },
    { "DF32M", SCE_GXM_DEPTH_STENCIL_FORMAT_DF32M, 4, 0xBE800000u, HAS_MASK_BIT },
};

#define FORMAT_COUNT (int)(sizeof(formats) / sizeof(formats[0]))

static const struct background_case {
    const char *name;
    float depth;
    unsigned char stencil;
    bool mask;
    int load;
    // The format flags a format needs to run the case, 0 for every format
    unsigned int needs;
    // Whether the fill clears bit 31 of the load word
    int clear_mask_bit;
} cases[] = {
    { "depth 0.5", 0.5f, 0x00, true, 0, 0, 0 },
    { "stencil 0x33", 1.0f, 0x33, true, 0, 0, 0 },
    { "mask false", 1.0f, 0x00, false, 0, 0, 0 },
    { "mask true", 1.0f, 0x00, true, 0, 0, 0 },
    { "depth 0.5 and stencil 0x33", 0.5f, 0x33, true, 0, 0, 0 },
    { "depth 0.75", 0.75f, 0x00, true, 0, INTEGER_DEPTH, 0 },
    { "depth 1/3", 1.0f / 3.0f, 0x00, true, 0, INTEGER_DEPTH, 0 },
    { "force load", 0.5f, 0x33, true, 1, 0, 0 },
    { "force load, mask false", 0.5f, 0x33, false, 1, 0, 0 },
    { "force load, bit 31 clear", 0.5f, 0x33, true, 1, HAS_MASK_BIT, 1 },
};

#define CASE_COUNT (int)(sizeof(cases) / sizeof(cases[0]))

// A probe rectangle from (x, y) at depth z, with its depth and stencil tests and the stencil ref
static const struct probe {
    float x, y;
    SceGxmDepthFunc depth;
    SceGxmStencilFunc stencil;
    float z;
    unsigned char ref;
} probes[PROBE_COUNT] = {
    { 4, 4, SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_STENCIL_FUNC_ALWAYS, 0.6f, 0 },
    { 12, 4, SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_STENCIL_FUNC_ALWAYS, 0.4f, 0 },
    { 20, 4, SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_STENCIL_FUNC_ALWAYS, 0.2f, 0 },
    { 4, 12, SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_STENCIL_FUNC_EQUAL, 0.5f, 0x33 },
    { 12, 12, SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_STENCIL_FUNC_EQUAL, 0.5f, 0x11 },
    { 20, 12, SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_STENCIL_FUNC_EQUAL, 0.5f, 0x00 },
    { 28, 4, SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_STENCIL_FUNC_ALWAYS, 0.5f, 0 },
    { 4, 20, SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_STENCIL_FUNC_ALWAYS, 0.125f, 0x55 },
};

static unsigned int *color_mem;
static unsigned char *depth_mem;
static SceGxmColorSurface color_surface;
static SceGxmRenderTarget *target;
static SceGxmFragmentProgram *program;
static SceGxmDepthStencilSurface surfaces[FORMAT_COUNT];

// Returns the bits of a float
static unsigned int float_bits(float value) {
    unsigned int bits;
    sceClibMemcpy(&bits, &value, sizeof(bits));
    return bits;
}

// Stores word into every word of the depth block, one volatile store each
static void fill_depth(unsigned int word) {
    volatile unsigned int *words = (volatile unsigned int *)depth_mem;
    for (int i = 0; i < BLOCK_BYTES / 4; i++)
        words[i] = word;
}

// Writes 0 to every pixel of the color surface
static void clear_color(void) {
    volatile unsigned int *pixels = color_mem;
    for (int i = 0; i < PIXELS; i++)
        pixels[i] = 0;
}

// Reads depth element i, of size bytes
static unsigned int read_element(unsigned int size, unsigned int i) {
    if (size == 4)
        return ((const volatile unsigned int *)depth_mem)[i];
    return ((const volatile unsigned short *)depth_mem)[i];
}

// The element index of sample (x, y) of tile (0, 0)
static unsigned int tile0_index(unsigned int x, unsigned int y) {
    return y * TILE + x;
}

// Prints one line with the three background getters of a surface
static void print_getters(const char *name, const SceGxmDepthStencilSurface *surface) {
    char line[160];
    const int len = sceClibSnprintf(line, sizeof(line), "%s: background depth, stencil and mask: 0x%08X 0x%02X %d\n",
                                    name, float_bits(sceGxmDepthStencilSurfaceGetBackgroundDepth(surface)),
                                    sceGxmDepthStencilSurfaceGetBackgroundStencil(surface),
                                    sceGxmDepthStencilSurfaceGetBackgroundMask(surface) ? 1 : 0);
    test_output(line, len < (int)sizeof(line) ? len : (int)sizeof(line) - 1);
}

// Prints how many depth elements differ from fill, by tile, the untouched sample of tile (0, 0) and
// the sample under the write probe
static void report_depth(const char *name, unsigned int size, unsigned int fill) {
    const unsigned int count = BLOCK_BYTES / size;
    const unsigned int fill_element = size == 4 ? fill : (fill & 0xFFFF);
    int changed = 0, past = 0;
    int tiles[TILES] = { 0 };
    for (unsigned int i = 0; i < count; i++) {
        if (read_element(size, i) == fill_element)
            continue;
        changed++;
        if (i < PIXELS)
            tiles[i / TILE_ELEMENTS]++;
        else
            past++;
    }
    PRINTF(changed, "%s: changed elements", name);
    if (changed > 0) {
        for (int t = 0; t < TILES; t++) {
            if (tiles[t] > 0)
                PRINTF(tiles[t], "%s: changed elements in elements %d to %d", name, t * TILE_ELEMENTS,
                       t * TILE_ELEMENTS + TILE_ELEMENTS - 1);
        }
        if (past > 0)
            PRINTF(past, "%s: changed elements past the tiles", name);
    }
    const unsigned int untouched = read_element(size, tile0_index(UNTOUCHED_X, UNTOUCHED_Y));
    int same = 0;
    for (unsigned int i = 0; i < TILE_ELEMENTS; i++) {
        if (read_element(size, i) == untouched)
            same++;
    }
    PRINTF(untouched, "%s: element of (%d, %d)", name, UNTOUCHED_X, UNTOUCHED_Y);
    PRINTF(same, "%s: elements of tile (0, 0) with that value", name);
    const struct probe *w = &probes[WRITE_PROBE];
    PRINTF(read_element(size, tile0_index((unsigned int)w->x, (unsigned int)w->y)), "%s: element of (%d, %d)", name,
           (int)w->x, (int)w->y);
}

// Returns how many pixels of the probe rectangle are green
static int probe_green(const struct probe *p) {
    const volatile unsigned int *pixels = color_mem;
    int green = 0;
    for (int y = (int)p->y; y < (int)p->y + PROBE_SIZE; y++) {
        for (int x = (int)p->x; x < (int)p->x + PROBE_SIZE; x++) {
            if (pixels[y * SIZE + x] == GREEN)
                green++;
        }
    }
    return green;
}

// Whether a format draws a probe. Formats with no stencil skip the probes with a stencil test other
// than ALWAYS.
static int draws_probe(const struct format_info *format, const struct probe *p) {
    return (format->flags & HAS_STENCIL) || p->stencil == SCE_GXM_STENCIL_FUNC_ALWAYS;
}

// Prints one line with the green pixels of each probe, -1 for the probes the format doesn't draw
static void report_probes(const char *name, const struct format_info *format) {
    char line[160];
    int len = sceClibSnprintf(line, sizeof(line), "%s: green pixels of the probes:", name);
    for (int i = 0; i < PROBE_COUNT && len < (int)sizeof(line); i++) {
        const int green = draws_probe(format, &probes[i]) ? probe_green(&probes[i]) : -1;
        len += sceClibSnprintf(line + len, sizeof(line) - len, " %d", green);
    }
    if (len < (int)sizeof(line))
        len += sceClibSnprintf(line + len, sizeof(line) - len, "\n");
    test_output(line, len < (int)sizeof(line) ? len : (int)sizeof(line) - 1);
}

// Sets the depth test, depth writes and stencil test of a draw. The stencil ops are KEEP, except
// that a draw that writes depth on a format with a stencil replaces the stencil with ref where it
// passes.
static void draw_state(SceGxmDepthFunc depth, SceGxmStencilFunc stencil, unsigned char ref, int write,
                       const struct format_info *format) {
    const SceGxmDepthWriteMode depth_write = write ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED;
    const SceGxmStencilOp pass =
        write && (format->flags & HAS_STENCIL) ? SCE_GXM_STENCIL_OP_REPLACE : SCE_GXM_STENCIL_OP_KEEP;
    sceGxmSetFrontDepthFunc(render_context, depth);
    sceGxmSetBackDepthFunc(render_context, depth);
    sceGxmSetFrontDepthWriteEnable(render_context, depth_write);
    sceGxmSetBackDepthWriteEnable(render_context, depth_write);
    sceGxmSetFrontStencilFunc(render_context, stencil, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, pass, 0xFF,
                              0xFF);
    sceGxmSetBackStencilFunc(render_context, stencil, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, pass, 0xFF,
                             0xFF);
    sceGxmSetFrontStencilRef(render_context, ref);
    sceGxmSetBackStencilRef(render_context, ref);
}

// Runs one scene with one rectangle at depth 0.5, the depth test ALWAYS, no writes, and the stencil
// test stencil with ref 0, and prints the first error of the scene
static void stencil_scene(int f, SceGxmStencilFunc stencil, const char *stencil_name) {
    clear_color();
    fill_depth(FILL_WORD);
    const int begin = render_begin_surface(target, NULL, &color_surface, &surfaces[f], SIZE, SIZE);
    if (begin >= 0) {
        draw_state(SCE_GXM_DEPTH_FUNC_ALWAYS, stencil, 0, 0, &formats[f]);
        render_rect(program, 4, 4, 4 + PROBE_SIZE, 4 + PROBE_SIZE, 0.5f, GREEN);
    }
    const int result = render_end_surface();
    PRINTF(begin < 0 ? begin : result, "%s: scene with one stencil %s draw", formats[f].name, stencil_name);
}

static void run_case(int f, const struct background_case *c) {
    const struct format_info *format = &formats[f];
    if ((format->flags & c->needs) != c->needs)
        return;
    SceGxmDepthStencilSurface *surface = &surfaces[f];
    char name[64];
    sceClibSnprintf(name, sizeof(name), "%s, %s", format->name, c->name);
    sceGxmDepthStencilSurfaceSetBackgroundDepth(surface, c->depth);
    sceGxmDepthStencilSurfaceSetBackgroundStencil(surface, c->stencil);
    sceGxmDepthStencilSurfaceSetBackgroundMask(surface, c->mask);
    sceGxmDepthStencilSurfaceSetForceLoadMode(surface, c->load ? SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED
                                                               : SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    print_getters(name, surface);
    unsigned int fill = c->load ? format->load_word : FILL_WORD;
    if (c->clear_mask_bit)
        fill &= ~MASK_BIT;
    clear_color();
    fill_depth(fill);
    const int begin = render_begin_surface(target, NULL, &color_surface, surface, SIZE, SIZE);
    if (begin >= 0) {
        for (int i = 0; i < PROBE_COUNT; i++) {
            const struct probe *p = &probes[i];
            if (!draws_probe(format, p))
                continue;
            draw_state(p->depth, p->stencil, p->ref, i == WRITE_PROBE, format);
            render_rect(program, p->x, p->y, p->x + PROBE_SIZE, p->y + PROBE_SIZE, p->z, GREEN);
        }
    }
    const int result = render_end_surface();
    PRINTF(begin, "%s: begin scene", name);
    PRINTF(result, "%s: render", name);
    if (begin < 0)
        return;
    report_depth(name, format->bytes, fill);
    report_probes(name, format);
}

// Makes the memory blocks, the color surface and the render target, and prints each step
static void setup_surfaces(void) {
    int error = 0;
    color_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
    PRINT("allocate the color memory", error);
    error = 0;
    depth_mem = render_surface_memory(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, BLOCK_BYTES, &error);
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
    for (int f = 0; f < FORMAT_COUNT; f++) {
        SceGxmDepthStencilSurface *surface = &surfaces[f];
        const int init = sceGxmDepthStencilSurfaceInit(surface, formats[f].format, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED,
                                                       SIZE, depth_mem, NULL);
        PRINTF(init, "%s: depth stencil surface init", formats[f].name);
        if (init < 0)
            continue;
        print_getters(formats[f].name, surface);
        sceGxmDepthStencilSurfaceSetForceStoreMode(surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
        stencil_scene(f, SCE_GXM_STENCIL_FUNC_NEVER, "NEVER");
        stencil_scene(f, SCE_GXM_STENCIL_FUNC_EQUAL, "EQUAL");
        for (int c = 0; c < CASE_COUNT; c++)
            run_case(f, &cases[c]);
    }
    PRINT("destroy the render target", sceGxmDestroyRenderTarget(target));
    test_exit();
    return 0;
}
